#pragma once

#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

#define BIN_BLOB_SIZE 32768
#define EDB_NAND_PAGE_SIZE 2048U
#define EDB_NAND_PAGES_PER_BLOCK 64U
#define EDB_NAND_TOTAL_BLOCKS 1024U
#define EDB_NAND_TOTAL_PAGES (EDB_NAND_TOTAL_BLOCKS * EDB_NAND_PAGES_PER_BLOCK)

typedef struct flashImg {
    FILE *f;
    const char *filename;
    uint32_t toPage;
    bool bootImg;
} flashImg;

class EDBInterface {
private:
    int hCMDf = -1;
    int hDATf = -1;
    static constexpr size_t wrBufSize = 512;
    char *wrBuf = nullptr;
    char *sendBuf = nullptr;
    char *devicePath = nullptr;
    bool shouldUnmount = false;
    volatile sig_atomic_t *interruptFlag = nullptr;

    char *createCmdPath();
    char *createDatPath();
    bool isInterrupted() const;
    bool allocBuffers();
    void sleepInterruptible(unsigned int totalMs) const;

public:
    char *c_mnt_path = nullptr;

    EDBInterface() = default;
    ~EDBInterface();
    EDBInterface(const EDBInterface &) = delete;
    EDBInterface &operator=(const EDBInterface &) = delete;

    void setInterruptFlag(volatile sig_atomic_t *flag);
    bool waitStr(const char *str);
    bool wrStr(const char *str);
    bool wrDat(const char *dat, size_t len);
    bool rdDat(char *dat, size_t len, size_t *rbcnt);
    bool eraseBlock(unsigned int block);
    bool flash(flashImg item);
    void reboot();
    void vm_suspend();
    void vm_resume();
    void vm_reset();
    void mscmode();
    bool ping();
    void close();
    int open();
    int openAtPath(const char *mountPath);
};
