#include "EDBInterface.h"

#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <unistd.h>
#include <vector>

using namespace std;

namespace {

volatile sig_atomic_t g_interrupted = 0;

void handleInterrupt(int /*sig*/) {
    if (g_interrupted) {
        _exit(130);
    }
    g_interrupted = 1;
    const char msg[] = "\nInterrupted, cleaning up...\n";
    ssize_t ignored = write(STDERR_FILENO, msg, sizeof(msg) - 1);
    (void)ignored;
}

void showUsage() {
    cout << "Note: Serial mode is deprecated and only USB MSC mode is supported." << endl;
    cout << "Usage:" << endl;
    cout << "\t-f <bin file> <page> [b] (Specify 'b' to flash as boot image.)" << endl;
    cout << "\t-s Use USB MSC high-speed mode (default; accepted for compatibility)." << endl;
    cout << "\t-r Reboot if all operations are done." << endl;
    cout << "\t-m Enter Mass Storage mode (cannot be combined with -f)." << endl;
    cout << "\t-h Show this help message." << endl;
}

bool parsePageArg(const char *arg, uint32_t &outPage) {
    if (arg == nullptr || arg[0] == '\0') {
        return false;
    }
    if (arg[0] == '-' || arg[0] == '+' || isspace(static_cast<unsigned char>(arg[0]))) {
        return false;
    }
    errno = 0;
    char *endptr = nullptr;
    unsigned long val = strtoul(arg, &endptr, 10);
    if (errno != 0 || endptr == arg || *endptr != '\0' || val > UINT32_MAX) {
        return false;
    }
    outPage = static_cast<uint32_t>(val);
    return true;
}

void closeAllFiles(vector<flashImg> &imglist) {
    for (flashImg &item : imglist) {
        if (item.f != nullptr) {
            if (fclose(item.f) != 0) {
                perror("fclose");
            }
            item.f = nullptr;
        }
    }
}

} // namespace

int main(int argc, char *argv[]) {
    struct sigaction sigHandler{};
    sigHandler.sa_handler = handleInterrupt;
    sigemptyset(&sigHandler.sa_mask);
    sigHandler.sa_flags = 0;
    sigaction(SIGINT, &sigHandler, nullptr);
    sigaction(SIGTERM, &sigHandler, nullptr);

    vector<flashImg> imglist;
    bool reboot = false;
    bool mscmode = false;

    if (argc < 2) {
        showUsage();
        return 1;
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            showUsage();
            closeAllFiles(imglist);
            return 0;
        } else if (strcmp(argv[i], "-f") == 0) {
            if (i + 2 >= argc) {
                cerr << "Error: -f requires <bin file> <page> [b]." << endl;
                showUsage();
                closeAllFiles(imglist);
                return 1;
            }

            uint32_t page = 0;
            if (!parsePageArg(argv[i + 2], page)) {
                cerr << "Error: invalid page number '" << argv[i + 2] << "'." << endl;
                closeAllFiles(imglist);
                return 1;
            }
            if (page >= EDB_NAND_TOTAL_PAGES) {
                cerr << "Error: page " << page << " exceeds NAND limit (" << EDB_NAND_TOTAL_PAGES
                     << " pages)." << endl;
                closeAllFiles(imglist);
                return 1;
            }

            flashImg item{};
            item.filename = argv[i + 1];
            item.toPage = page;
            item.bootImg = false;
            item.f = fopen(argv[i + 1], "rb");
            if (!item.f) {
                cerr << "Open: " << argv[i + 1] << " Failed: " << strerror(errno) << endl;
                closeAllFiles(imglist);
                return 1;
            }

            if (i + 3 < argc && strcmp(argv[i + 3], "b") == 0) {
                printf("Set as boot img.\n");
                item.bootImg = true;
                i += 3;
            } else {
                i += 2;
            }

            printf("Flash to page: %u\n", item.toPage);
            imglist.push_back(item);
        } else if (strcmp(argv[i], "-r") == 0) {
            reboot = true;
        } else if (strcmp(argv[i], "-m") == 0) {
            mscmode = true;
        } else if (strcmp(argv[i], "-s") == 0) {
            // USB MSC mode is always used on Unix; accepted for CLI compatibility.
        } else {
            cerr << "Error: unknown argument '" << argv[i] << "'." << endl;
            showUsage();
            closeAllFiles(imglist);
            return 1;
        }
    }

    if (mscmode && !imglist.empty()) {
        cerr << "Error: -m (Mass Storage mode) cannot be combined with -f (flash)." << endl;
        closeAllFiles(imglist);
        return 1;
    }

    if (!mscmode && !reboot && imglist.empty()) {
        cerr << "Error: no operation specified." << endl;
        showUsage();
        return 1;
    }

    EDBInterface edb;
    edb.setInterruptFlag(&g_interrupted);

    if (edb.open() != 0) {
        closeAllFiles(imglist);
        edb.close();
        return g_interrupted ? 130 : 1;
    }

    if (!edb.ping()) {
        cerr << "Device not responding." << endl;
        closeAllFiles(imglist);
        edb.close();
        return g_interrupted ? 130 : 10;
    }

    if (mscmode) {
        edb.vm_suspend();
        edb.mscmode();
        closeAllFiles(imglist);
        edb.close();
        return 0;
    }

    bool flashOk = true;
    if (!imglist.empty()) {
        edb.vm_suspend();
        for (flashImg &item : imglist) {
            if (g_interrupted) {
                flashOk = false;
                break;
            }
            if (!edb.flash(item)) {
                cerr << "Flashing failed: " << item.filename << endl;
                flashOk = false;
                break;
            }
            if (item.f != nullptr) {
                if (fclose(item.f) != 0) {
                    perror("fclose");
                }
                item.f = nullptr;
            }
        }
    }

    closeAllFiles(imglist);

    if (!flashOk || g_interrupted) {
        edb.close();
        return g_interrupted ? 130 : 1;
    }

    if (reboot) {
        edb.reboot();
    }

    edb.close();
    return 0;
}
