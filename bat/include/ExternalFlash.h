#ifndef EXTERNAL_FLASH_H
#define EXTERNAL_FLASH_H

#include <stddef.h>
#include <stdint.h>

// The 2 MB flash chip on the board, connected by QSPI. Kept powered down except
// between begin() and end(), which must always be paired.
namespace ExternalFlash {
    static const uint32_t PAGE_SIZE   = 256;
    static const uint32_t SECTOR_SIZE = 4096;

    bool     begin();     // false if the chip does not answer; end() is still needed
    void     end();
    uint32_t size();      // bytes, valid after begin()

    bool read(uint32_t address, void* data, size_t len);
    bool write(uint32_t address, const void* data, size_t len);   // waits until written
    bool eraseSector(uint32_t address);                           // waits until erased
}

#endif // EXTERNAL_FLASH_H
