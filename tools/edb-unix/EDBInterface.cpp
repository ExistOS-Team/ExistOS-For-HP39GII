#include "EDBInterface.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <iostream>
#include <sstream>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using namespace std;

constexpr size_t EDBInterface::wrBufSize;

namespace {

long long getTime() {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return static_cast<long long>(ts.tv_sec) * 1000LL +
           static_cast<long long>(ts.tv_nsec) / 1000000LL;
}

unsigned char blockChksum(const char *block, size_t blockSize) {
    unsigned char sum = 0x5A;
    for (size_t i = 0; i < blockSize; i++) {
        sum = static_cast<unsigned char>(sum + static_cast<unsigned char>(block[i]));
    }
    return sum;
}

bool writeAllAtStart(int fd, const void *buf, size_t len, volatile sig_atomic_t *interruptFlag) {
    if (fd < 0 || buf == nullptr || len == 0) {
        return false;
    }
    if (lseek(fd, 0, SEEK_SET) == static_cast<off_t>(-1)) {
        return false;
    }
    const char *p = static_cast<const char *>(buf);
    size_t total = 0;
    while (total < len) {
        ssize_t n = ::write(fd, p + total, len - total);
        if (n < 0) {
            if (errno == EINTR) {
                if (interruptFlag != nullptr && *interruptFlag != 0) {
                    return false;
                }
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        total += static_cast<size_t>(n);
    }
    return true;
}

ssize_t readAtStart(int fd, void *buf, size_t len, volatile sig_atomic_t *interruptFlag) {
    if (fd < 0 || buf == nullptr || len == 0) {
        return -1;
    }
    if (lseek(fd, 0, SEEK_SET) == static_cast<off_t>(-1)) {
        return -1;
    }
    ssize_t n;
    do {
        n = ::read(fd, buf, len);
    } while (n < 0 && errno == EINTR && (interruptFlag == nullptr || *interruptFlag == 0));
    return n;
}

bool isValidDevicePath(const char *path) {
    if (path == nullptr || strncmp(path, "/dev/", 5) != 0) {
        return false;
    }
    size_t len = strlen(path);
    if (len <= 5 || len >= 256) {
        return false;
    }
    for (size_t i = 5; i < len; i++) {
        unsigned char c = static_cast<unsigned char>(path[i]);
        if (!(isalnum(c) || c == '/' || c == '_' || c == '-' || c == '.')) {
            return false;
        }
    }
    if (strstr(path, "..") != nullptr) {
        return false;
    }
    return true;
}

bool runCommandCapture(const vector<string> &argv, string &output, int *exitStatus = nullptr) {
    output.clear();
    if (exitStatus != nullptr) {
        *exitStatus = -1;
    }
    if (argv.empty()) {
        return false;
    }

    int pipefd[2];
    if (pipe(pipefd) != 0) {
        return false;
    }

    vector<char *> c_argv;
    c_argv.reserve(argv.size() + 1);
    for (const string &arg : argv) {
        c_argv.push_back(const_cast<char *>(arg.c_str()));
    }
    c_argv.push_back(nullptr);

    pid_t pid = fork();
    if (pid < 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        return false;
    }

    if (pid == 0) {
        ::close(pipefd[0]);
        if (dup2(pipefd[1], STDOUT_FILENO) < 0) {
            _exit(127);
        }
        ::close(pipefd[1]);
        execvp(c_argv[0], c_argv.data());
        _exit(127);
    }

    ::close(pipefd[1]);
    char buf[1024];
    while (true) {
        ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
        if (n > 0) {
            output.append(buf, static_cast<size_t>(n));
        } else if (n == 0) {
            break;
        } else {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
    }
    ::close(pipefd[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            return false;
        }
    }

    if (exitStatus != nullptr) {
        if (WIFEXITED(status)) {
            *exitStatus = WEXITSTATUS(status);
        } else if (WIFSIGNALED(status)) {
            *exitStatus = 128 + WTERMSIG(status);
        } else {
            *exitStatus = -1;
        }
    }
    return true;
}

bool extractQuotedField(const string &line, const string &key, string &value) {
    string prefix = key + "=\"";
    size_t start = line.find(prefix);
    if (start == string::npos) {
        return false;
    }
    start += prefix.size();
    size_t end = line.find('"', start);
    if (end == string::npos || end == start) {
        return false;
    }
    value = line.substr(start, end - start);
    return true;
}

char *dupCString(const string &s) {
    char *copy = static_cast<char *>(malloc(s.size() + 1));
    if (copy == nullptr) {
        return nullptr;
    }
    memcpy(copy, s.c_str(), s.size() + 1);
    return copy;
}

bool findExistOSDevice(string &outDevPath, string &outMatchedLine) {
    string lsblkOutput;
    int status = -1;
    if (!runCommandCapture({"lsblk", "-d", "-P", "-p", "-o", "HOTPLUG,VENDOR,LABEL,KNAME"},
                           lsblkOutput, &status) ||
        status != 0) {
        return false;
    }

    istringstream iss(lsblkOutput);
    string line;
    while (getline(iss, line)) {
        string hotplug;
        string vendor;
        string kname;
        if (extractQuotedField(line, "HOTPLUG", hotplug) && hotplug == "1" &&
            extractQuotedField(line, "VENDOR", vendor) && vendor.find("ExistOS") != string::npos &&
            extractQuotedField(line, "KNAME", kname) && isValidDevicePath(kname.c_str())) {
            outDevPath = kname;
            outMatchedLine = line;
            return true;
        }
    }
    return false;
}

bool findExistOSMountPoint(const string &expectedDevPath, string &outMountPath) {
    string lsblkOutput;
    int status = -1;
    string fieldKey = "MOUNTPOINTS";
    if (!runCommandCapture(
            {"lsblk", "-d", "-P", "-p", "-o", "HOTPLUG,VENDOR,LABEL,KNAME,MOUNTPOINTS"},
            lsblkOutput, &status) ||
        status != 0) {
        fieldKey = "MOUNTPOINT";
        if (!runCommandCapture(
                {"lsblk", "-d", "-P", "-p", "-o", "HOTPLUG,VENDOR,LABEL,KNAME,MOUNTPOINT"},
                lsblkOutput, &status) ||
            status != 0) {
            return false;
        }
    }

    istringstream iss(lsblkOutput);
    string line;
    while (getline(iss, line)) {
        string hotplug;
        string vendor;
        string kname;
        string mnt;
        if (extractQuotedField(line, "HOTPLUG", hotplug) && hotplug == "1" &&
            extractQuotedField(line, "VENDOR", vendor) && vendor.find("ExistOS") != string::npos &&
            extractQuotedField(line, fieldKey, mnt)) {
            if (extractQuotedField(line, "KNAME", kname) && !expectedDevPath.empty() &&
                kname != expectedDevPath) {
                continue;
            }
            size_t multiSep = mnt.find("\\x0a");
            if (multiSep != string::npos) {
                mnt = mnt.substr(0, multiSep);
            }
            if (!mnt.empty()) {
                outMountPath = mnt;
                return true;
            }
        }
    }
    return false;
}

} // namespace

EDBInterface::~EDBInterface() {
    close();
}

void EDBInterface::setInterruptFlag(volatile sig_atomic_t *flag) {
    interruptFlag = flag;
}

bool EDBInterface::isInterrupted() const {
    return interruptFlag != nullptr && *interruptFlag != 0;
}

void EDBInterface::sleepInterruptible(unsigned int totalMs) const {
    constexpr unsigned int stepMs = 50;
    unsigned int elapsed = 0;
    while (elapsed < totalMs && !isInterrupted()) {
        unsigned int chunk = std::min(stepMs, totalMs - elapsed);
        usleep(chunk * 1000U);
        elapsed += chunk;
    }
}

bool EDBInterface::allocBuffers() {
    free(wrBuf);
    wrBuf = nullptr;
    free(sendBuf);
    sendBuf = nullptr;

    void *alignedWr = nullptr;
    if (posix_memalign(&alignedWr, 4096, wrBufSize) != 0 || alignedWr == nullptr) {
        cerr << "Failed to allocate aligned command buffer." << endl;
        return false;
    }
    wrBuf = static_cast<char *>(alignedWr);
    memset(wrBuf, 0, wrBufSize);

    void *alignedSend = nullptr;
    if (posix_memalign(&alignedSend, 4096, BIN_BLOB_SIZE) != 0 || alignedSend == nullptr) {
        cerr << "Failed to allocate aligned data buffer." << endl;
        free(wrBuf);
        wrBuf = nullptr;
        return false;
    }
    sendBuf = static_cast<char *>(alignedSend);
    memset(sendBuf, 0xFF, BIN_BLOB_SIZE);

    return true;
}

char *EDBInterface::createCmdPath() {
    if (c_mnt_path == nullptr) {
        return nullptr;
    }
    static constexpr const char kName[] = "cmd_port";
    size_t len = strlen(c_mnt_path);
    char *s = static_cast<char *>(malloc(len + 1 + sizeof(kName)));
    if (s == nullptr) {
        return nullptr;
    }
    memcpy(s, c_mnt_path, len);
    size_t pos = len;
    if (len > 0 && c_mnt_path[len - 1] != '/') {
        s[pos++] = '/';
    }
    memcpy(s + pos, kName, sizeof(kName));
    return s;
}

char *EDBInterface::createDatPath() {
    if (c_mnt_path == nullptr) {
        return nullptr;
    }
    static constexpr const char kName[] = "dat_port";
    size_t len = strlen(c_mnt_path);
    char *s = static_cast<char *>(malloc(len + 1 + sizeof(kName)));
    if (s == nullptr) {
        return nullptr;
    }
    memcpy(s, c_mnt_path, len);
    size_t pos = len;
    if (len > 0 && c_mnt_path[len - 1] != '/') {
        s[pos++] = '/';
    }
    memcpy(s + pos, kName, sizeof(kName));
    return s;
}

bool EDBInterface::waitStr(const char *str) {
    if (str == nullptr || wrBuf == nullptr || hCMDf < 0) {
        return false;
    }

    constexpr int maxRetries = 40;
    for (int attempt = 1; attempt <= maxRetries; attempt++) {
        if (isInterrupted()) {
            return false;
        }
        memset(wrBuf, 0, wrBufSize);
        ssize_t ret = readAtStart(hCMDf, wrBuf, wrBufSize, interruptFlag);
        if (ret > 0) {
            wrBuf[wrBufSize - 1] = '\0';
            if (strcmp(str, wrBuf) == 0) {
                return true;
            }
            if (attempt == 1 || attempt % 10 == 0 || attempt == maxRetries) {
                cerr << "Sync failed (unexpected reply), attempt " << attempt << "/" << maxRetries
                     << endl;
            }
        } else if (ret < 0) {
            if (attempt == 1 || attempt % 10 == 0 || attempt == maxRetries) {
                cerr << "Sync failed (I/O error: " << strerror(errno) << "), attempt " << attempt
                     << "/" << maxRetries << endl;
            }
        } else {
            if (attempt == 1 || attempt % 10 == 0 || attempt == maxRetries) {
                cerr << "Sync failed (empty read), attempt " << attempt << "/" << maxRetries
                     << endl;
            }
        }

        if (attempt < maxRetries) {
            usleep(50000);
        }
    }

    return false;
}

bool EDBInterface::wrStr(const char *str) {
    if (str == nullptr || wrBuf == nullptr || hCMDf < 0) {
        return false;
    }
    size_t slen = strlen(str);
    if (slen >= wrBufSize) {
        cerr << "Command string exceeds buffer size (" << slen << " >= " << wrBufSize << ")."
             << endl;
        return false;
    }
    memset(wrBuf, 0, wrBufSize);
    memcpy(wrBuf, str, slen + 1);
    return writeAllAtStart(hCMDf, wrBuf, wrBufSize, interruptFlag);
}

bool EDBInterface::wrDat(const char *dat, size_t len) {
    if (dat == nullptr || len == 0 || hDATf < 0) {
        return false;
    }
    return writeAllAtStart(hDATf, dat, len, interruptFlag);
}

bool EDBInterface::rdDat(char *dat, size_t len, size_t *rbcnt) {
    if (rbcnt != nullptr) {
        *rbcnt = 0;
    }
    if (dat == nullptr || wrBuf == nullptr || hCMDf < 0 || len == 0 || len > wrBufSize) {
        return false;
    }
    memset(dat, 0, len);
    memset(wrBuf, 0, wrBufSize);
    ssize_t ret = readAtStart(hCMDf, wrBuf, wrBufSize, interruptFlag);
    if (ret <= 0) {
        return false;
    }
    size_t copyLen = std::min(static_cast<size_t>(ret), len);
    memcpy(dat, wrBuf, copyLen);
    if (rbcnt != nullptr) {
        *rbcnt = copyLen;
    }
    return true;
}

bool EDBInterface::eraseBlock(unsigned int block) {
    if (block >= EDB_NAND_TOTAL_BLOCKS) {
        fprintf(stderr, "Erase block out of range: %u (max %u)\n", block,
                EDB_NAND_TOTAL_BLOCKS - 1U);
        return false;
    }
    char cmdbuf[64];
    int n = snprintf(cmdbuf, sizeof(cmdbuf), "ERASEB:%u\n", block);
    if (n < 0 || static_cast<size_t>(n) >= sizeof(cmdbuf)) {
        return false;
    }
    if (!this->wrStr(cmdbuf)) {
        fprintf(stderr, "Failed to send ERASEB command for block %u\n", block);
        return false;
    }
    if (!this->waitStr("EROK\n")) {
        fprintf(stderr, "Erase block timed out: %u\n", block);
        return false;
    }
    return true;
}

bool EDBInterface::flash(flashImg item) {
    if (item.f == nullptr || sendBuf == nullptr || wrBuf == nullptr || hCMDf < 0 || hDATf < 0) {
        cerr << "Invalid flash state or file handle." << endl;
        return false;
    }

    const char *fname = (item.filename != nullptr) ? item.filename : "(unknown)";

    if (fseek(item.f, 0, SEEK_END) != 0) {
        perror("fseek");
        return false;
    }
    long rawSize = ftell(item.f);
    if (rawSize <= 0) {
        cerr << "Invalid or empty file: " << fname << endl;
        return false;
    }
    if (fseek(item.f, 0, SEEK_SET) != 0) {
        perror("fseek");
        return false;
    }

    size_t fsize = static_cast<size_t>(rawSize);
    constexpr size_t maxNandBytes =
        static_cast<size_t>(EDB_NAND_TOTAL_PAGES) * EDB_NAND_PAGE_SIZE;
    if (fsize > maxNandBytes) {
        cerr << "Image too large for 128 MB NAND (" << fsize << " bytes > " << maxNandBytes
             << " bytes): " << fname << endl;
        return false;
    }

    constexpr uint32_t pagesPerBlob = BIN_BLOB_SIZE / EDB_NAND_PAGE_SIZE;
    size_t numChunks = (fsize + BIN_BLOB_SIZE - 1) / BIN_BLOB_SIZE;
    size_t totalPages = numChunks * pagesPerBlob;
    size_t imgPages = (fsize + EDB_NAND_PAGE_SIZE - 1) / EDB_NAND_PAGE_SIZE;

    if (item.toPage >= EDB_NAND_TOTAL_PAGES ||
        totalPages > static_cast<size_t>(EDB_NAND_TOTAL_PAGES - item.toPage)) {
        cerr << "Flash range exceeds 128 MB NAND bounds (start page " << item.toPage
             << ", total pages " << totalPages << ", limit " << EDB_NAND_TOTAL_PAGES << ")."
             << endl;
        return false;
    }

    if (item.toPage % pagesPerBlob != 0) {
        cerr << "Target page " << item.toPage << " is not aligned to " << pagesPerBlob
             << "-page (32 KB) program chunk boundary." << endl;
        return false;
    }

    if (item.toPage % EDB_NAND_PAGES_PER_BLOCK != 0) {
        if (item.bootImg) {
            cerr << "Boot image target page " << item.toPage
                 << " must be aligned to 64-page block boundary for MKNCB." << endl;
            return false;
        }
        cerr << "Warning: target page " << item.toPage
             << " is not 64-page block aligned; erasing block "
             << (item.toPage / EDB_NAND_PAGES_PER_BLOCK) << " will erase earlier pages in that block."
             << endl;
    }

    if (!this->ping()) {
        cerr << "Device not responding." << endl;
        return false;
    }
    if (!this->wrStr("RESETDBUF\n") || !this->waitStr("READY\n")) {
        cerr << "Device not responding to RESETDBUF." << endl;
        return false;
    }

    cout << "Writing: " << fname << " (" << fsize << " bytes)..." << endl;

    char cmdbuf[64];
    size_t cnt = 0;
    size_t bytesSent = 0;
    uint32_t page_cnt = item.toPage;
    uint32_t last_block = UINT32_MAX;

    memset(sendBuf, 0xFF, BIN_BLOB_SIZE);
    while ((cnt = fread(sendBuf, 1, BIN_BLOB_SIZE, item.f)) > 0) {
        if (isInterrupted()) {
            cerr << "\nFlash interrupted." << endl;
            return false;
        }
        if (cnt < BIN_BLOB_SIZE && ferror(item.f)) {
            cerr << "\nError reading file: " << fname << endl;
            return false;
        }

        uint32_t block_cnt = page_cnt / EDB_NAND_PAGES_PER_BLOCK;
        long long st = getTime();

        uint8_t chksum = blockChksum(sendBuf, BIN_BLOB_SIZE);
        if (!this->wrDat(sendBuf, BIN_BLOB_SIZE)) {
            fprintf(stderr, "\nFailed to write data buffer at page %u\n", page_cnt);
            return false;
        }

        if (!this->wrStr("BUFCHK\n")) {
            fprintf(stderr, "\nFailed to send BUFCHK at page %u\n", page_cnt);
            return false;
        }

        memset(cmdbuf, 0, sizeof(cmdbuf));
        size_t rbcnt = 0;
        if (!this->rdDat(cmdbuf, 10, &rbcnt)) {
            fprintf(stderr, "\nFailed to read checksum at page %u\n", page_cnt);
            return false;
        }
        cmdbuf[rbcnt] = '\0';

        uint32_t rcshkdum = 0xFFFFFFFFU;
        if (sscanf(cmdbuf, "CHKSUM:%x", &rcshkdum) != 1) {
            fprintf(stderr, "\nInvalid checksum response at page %u: '%s'\n", page_cnt, cmdbuf);
            return false;
        }

        if (rcshkdum != chksum) {
            fprintf(stderr, "\nChecksum error at page %u: expecting %02x, got %02x instead\n",
                    page_cnt, chksum, rcshkdum);
            return false;
        }

        if (block_cnt != last_block) {
            if (!eraseBlock(block_cnt)) {
                fprintf(stderr, "\nErase Block Failed: %u\n", block_cnt);
                return false;
            }
        }

        int n = snprintf(cmdbuf, sizeof(cmdbuf), "PROGP:%u,%d\n",
                         page_cnt, item.bootImg ? 1 : 0);
        if (n < 0 || static_cast<size_t>(n) >= sizeof(cmdbuf)) {
            return false;
        }
        if (!this->wrStr(cmdbuf)) {
            fprintf(stderr, "\nFailed to send PROGP at page %u\n", page_cnt);
            return false;
        }
        if (!this->waitStr("PGOK\n")) {
            fprintf(stderr, "\nProgram page timed out: %u\n", page_cnt);
            return false;
        }

        bytesSent += cnt;
        long pos = ftell(item.f);
        size_t uploaded = (pos >= 0 && static_cast<size_t>(pos) <= fsize)
                              ? static_cast<size_t>(pos)
                              : std::min(bytesSent, fsize);

        if (page_cnt % 200 == 0 || uploaded == fsize) {
            long long elapsedMs = std::max(1LL, getTime() - st);
            long long speed = static_cast<long long>(BIN_BLOB_SIZE) / elapsedMs;
            size_t remaining = (uploaded < fsize) ? (fsize - uploaded) : 0;
            if (speed > 0) {
                long long remSec = static_cast<long long>(remaining) / speed / 1000;
                printf("Upload: %zu/%zu Page: %u Block: %u  chksum: %02x==%02x, %lld KB/s  %llds remaining        \r",
                       uploaded, fsize, page_cnt, block_cnt, chksum, rcshkdum, speed, remSec);
            } else {
                printf("Upload: %zu/%zu Page: %u Block: %u  chksum: %02x==%02x, <1 KB/s  ?s remaining        \r",
                       uploaded, fsize, page_cnt, block_cnt, chksum, rcshkdum);
            }
            fflush(stdout);
        }

        page_cnt += pagesPerBlob;
        last_block = block_cnt;
        memset(sendBuf, 0xFF, BIN_BLOB_SIZE);
    }

    if (ferror(item.f)) {
        cerr << "\nError reading file: " << fname << endl;
        return false;
    }
    printf("\n");

    if (item.bootImg) {
        cout << "Setting NCB..." << endl;
        memset(cmdbuf, 0, sizeof(cmdbuf));
        int n = snprintf(cmdbuf, sizeof(cmdbuf), "MKNCB:%u,%zu\n",
                         item.toPage / EDB_NAND_PAGES_PER_BLOCK, imgPages);
        if (n < 0 || static_cast<size_t>(n) >= sizeof(cmdbuf)) {
            return false;
        }
        if (!this->wrStr(cmdbuf)) {
            fprintf(stderr, "Failed to send MKNCB command for block %u\n",
                    item.toPage / EDB_NAND_PAGES_PER_BLOCK);
            return false;
        }
        if (!this->waitStr("MKOK\n")) {
            fprintf(stderr, "Setting NCB page timed out: %u\n",
                    item.toPage / EDB_NAND_PAGES_PER_BLOCK);
            return false;
        }
    }

    return true;
}

void EDBInterface::reboot() {
    (void)this->wrStr("REBOOT\n");
}

void EDBInterface::vm_suspend() {
    (void)this->wrStr("VMSUSPEND\n");
}

void EDBInterface::vm_resume() {
    (void)this->wrStr("VMRESUME\n");
}

void EDBInterface::vm_reset() {
    (void)this->wrStr("VMRESET\n");
}

void EDBInterface::mscmode() {
    (void)this->wrStr("MSCDATA\n");
}

bool EDBInterface::ping() {
    if (wrBuf == nullptr || hCMDf < 0) {
        return false;
    }

    int retry = 5;
    while (retry > 0 && !isInterrupted()) {
        if (this->wrStr("PING\n")) {
            memset(wrBuf, 0, wrBufSize);
            ssize_t ret = readAtStart(hCMDf, wrBuf, wrBufSize, interruptFlag);
            if (ret > 0) {
                wrBuf[wrBufSize - 1] = '\0';
                if (strcmp(wrBuf, "PONG\n") == 0) {
                    return true;
                }
            }
        }
        retry--;
        if (retry > 0) {
            sleepInterruptible(2000);
        }
    }

    return false;
}

void EDBInterface::close() {
    if (hCMDf >= 0) {
        ::close(hCMDf);
        hCMDf = -1;
    }
    if (hDATf >= 0) {
        ::close(hDATf);
        hDATf = -1;
    }

    if (shouldUnmount && devicePath != nullptr && devicePath[0] != '\0') {
        cout << "Unmounting USB device: " << devicePath << endl;
        string output;
        int status = -1;
        if (runCommandCapture({"udisksctl", "unmount", "-b", devicePath}, output, &status)) {
            if (!output.empty()) {
                cout << output;
                if (output.back() != '\n') {
                    cout << endl;
                }
            }
            if (status != 0) {
                cerr << "udisksctl unmount exited with status " << status << endl;
            }
        } else {
            cerr << "Failed to run udisksctl unmount." << endl;
        }
        shouldUnmount = false;
    }

    free(devicePath);
    devicePath = nullptr;

    free(c_mnt_path);
    c_mnt_path = nullptr;

    free(wrBuf);
    wrBuf = nullptr;

    free(sendBuf);
    sendBuf = nullptr;
}

int EDBInterface::openAtPath(const char *mountPath) {
    if (mountPath == nullptr || mountPath[0] == '\0') {
        cerr << "Invalid mount path." << endl;
        return -1;
    }

    if (hCMDf >= 0) {
        ::close(hCMDf);
        hCMDf = -1;
    }
    if (hDATf >= 0) {
        ::close(hDATf);
        hDATf = -1;
    }

    if ((wrBuf == nullptr || sendBuf == nullptr) && !allocBuffers()) {
        return -1;
    }

    char *newMnt = dupCString(mountPath);
    if (newMnt == nullptr) {
        cerr << "Out of memory." << endl;
        return -1;
    }
    free(c_mnt_path);
    c_mnt_path = newMnt;

    char *c_cmd_path = createCmdPath();
    char *c_dat_path = createDatPath();
    if (c_cmd_path == nullptr || c_dat_path == nullptr) {
        cerr << "Failed to construct port paths." << endl;
        free(c_cmd_path);
        free(c_dat_path);
        return -1;
    }

    const int directFlags = O_RDWR | O_CREAT | O_DIRECT | O_SYNC;
    const int syncFlags = O_RDWR | O_CREAT | O_SYNC;

    hCMDf = ::open(c_cmd_path, directFlags, 0666);
    if (hCMDf < 0 && errno == EINVAL) {
        cerr << "Warning: O_DIRECT unsupported for " << c_cmd_path
             << ", falling back to O_SYNC." << endl;
        hCMDf = ::open(c_cmd_path, syncFlags, 0666);
    }
    if (hCMDf < 0) {
        cerr << "Failed to open " << c_cmd_path << ": " << strerror(errno) << endl;
        free(c_cmd_path);
        free(c_dat_path);
        return -1;
    }

    hDATf = ::open(c_dat_path, directFlags, 0666);
    if (hDATf < 0 && errno == EINVAL) {
        cerr << "Warning: O_DIRECT unsupported for " << c_dat_path
             << ", falling back to O_SYNC." << endl;
        hDATf = ::open(c_dat_path, syncFlags, 0666);
    }
    if (hDATf < 0) {
        cerr << "Failed to open " << c_dat_path << ": " << strerror(errno) << endl;
        ::close(hCMDf);
        hCMDf = -1;
        free(c_cmd_path);
        free(c_dat_path);
        return -1;
    }

    free(c_cmd_path);
    free(c_dat_path);
    return 0;
}

int EDBInterface::open() {
    close();

    if (!allocBuffers()) {
        return -1;
    }

    cout << "Waiting for USB MSC connection: " << flush;

    string devPath;
    string matchedLine;
    for (int retry = 0; retry < 5; retry++) {
        if (isInterrupted()) {
            cerr << "interrupted." << endl;
            return -1;
        }
        if (findExistOSDevice(devPath, matchedLine)) {
            cout << endl << '\t' << matchedLine << endl;
            break;
        }
        if (retry == 4) {
            cerr << "timed out." << endl;
            return -1;
        }
        cout << ". " << flush;
        sleepInterruptible(2000);
    }

    if (devPath.empty() || !isValidDevicePath(devPath.c_str())) {
        cerr << "Invalid ExistOS device path." << endl;
        return -1;
    }

    devicePath = dupCString(devPath);
    if (devicePath == nullptr) {
        cerr << "Out of memory." << endl;
        return -1;
    }
    cout << "connected: " << devicePath << endl;

    cout << "Mounting USB device: " << devicePath << endl;
    string mountOut;
    int mountStatus = -1;
    if (!runCommandCapture({"udisksctl", "mount", "-b", devicePath}, mountOut, &mountStatus)) {
        cerr << "Failed to execute udisksctl mount." << endl;
        return -1;
    }
    if (!mountOut.empty()) {
        cout << mountOut;
        if (mountOut.back() != '\n') {
            cout << endl;
        }
    }
    shouldUnmount = true;

    cout << "Scanning mount points..." << endl;
    string mntPath;
    for (int retry = 0; retry < 5; retry++) {
        if (isInterrupted()) {
            cerr << "Interrupted while scanning mount points." << endl;
            return -1;
        }
        if (findExistOSMountPoint(devPath, mntPath)) {
            break;
        }
        if (retry < 4) {
            sleepInterruptible(200);
        }
    }

    if (mntPath.empty()) {
        cerr << "Mounting failed (no mount point found for " << devicePath << ")." << endl;
        return -1;
    }

    return openAtPath(mntPath.c_str());
}
