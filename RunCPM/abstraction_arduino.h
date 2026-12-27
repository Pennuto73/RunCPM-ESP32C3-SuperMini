#ifndef ABSTRACT_H
#define ABSTRACT_H

#ifdef PROFILE
    #define printf(a, b) Serial.println(b)
#endif

#if defined ARDUINO_SAM_DUE || ARDUINO_GIGA || defined ADAFRUIT_GRAND_CENTRAL_M4
    #define HostOS 0x01
#endif
#if defined CORE_TEENSY
    #define HostOS 0x04
#endif
#if defined ESP32
    #define HostOS 0x05
#endif
#if defined _STM32_DEF_
    #define HostOS 0x06
#endif
#if defined ARDUINO_ARCH_RP2040
    #define HostOS 0x07
#endif

// SdFat v2.x dropped File typedef; alias File32 (used with SdFat class)
#if defined(SD_FAT_VERSION) && SD_FAT_VERSION >= 20000
typedef File32 File;
#endif

/* Open file cache */
/*===============================================================================*/
// Upstream opens and closes the host file for every 128-byte CP/M record. On
// an SD card every close writes the data sector and the directory entry: on a
// 2 GB card that was ~170 ms per record written (0.75 KB/s, Phase 1 BENCH).
// Here the last FILE_CACHE_SLOTS files used by the record functions stay open.
// They are closed, and so written to the card, by any other file operation
// (directory, open, close via search, delete, rename, load...) and by
// _sys_cacheidle(), called by the console, after FILE_CACHE_IDLE_MS without
// record accesses. Power off within that time can lose the last records.
#ifndef FILE_CACHE_IDLE_MS
#define FILE_CACHE_IDLE_MS 1000
#endif
#define FILE_CACHE_SLOTS 2 // e.g. PIP: source and destination
#define FILE_CACHE_NAME 32 // host names are "A/0/FILENAME.EXT" (filename[17])

struct FileCacheSlot {
    File f;
    char name[FILE_CACHE_NAME]; // "" = free slot
    bool rw;                    // opened for writing too
    uint32_t used;              // millis() of the last access
};
static FileCacheSlot fileCache[FILE_CACHE_SLOTS];
static bool fileCacheOpen = false;
static uint32_t fileCacheUsed = 0;

// Closes (and writes back) the cached files.
void _sys_cacheclose(void) {
    if (!fileCacheOpen)
        return;
    for (auto &c : fileCache) {
        if (c.name[0])
            c.f.close();
        c.name[0] = 0;
    }
    fileCacheOpen = false;
}

// Called often by the console: writes the files back after a pause.
void _sys_cacheidle(void) {
    if (fileCacheOpen && millis() - fileCacheUsed >= FILE_CACHE_IDLE_MS)
        _sys_cacheclose();
}

// The open file for record I/O, from the cache when possible; NULL = cannot open.
static File *_sys_cacheopen(const char *fn, bool write) {
    uint32_t now = millis();
    FileCacheSlot *slot = NULL;
    for (auto &c : fileCache) {
        if (c.name[0] && strcmp(c.name, fn) == 0) {
            slot = &c;
            break;
        }
    }
    if (slot) {
        if (!write || slot->rw) {
            slot->used = fileCacheUsed = now;
            return &slot->f;
        }
        slot->f.close(); // read-only handle: open it again for writing
        slot->name[0] = 0;
    } else {
        if (strlen(fn) >= FILE_CACHE_NAME)
            return NULL;
        slot = &fileCache[0]; // a free slot, else the least recently used
        for (auto &c : fileCache) {
            if (!c.name[0]) {
                slot = &c;
                break;
            }
            if ((int32_t)(c.used - slot->used) < 0)
                slot = &c;
        }
        if (slot->name[0]) {
            slot->f.close();
            slot->name[0] = 0;
        }
    }
    slot->f = SD.open(fn, O_RDWR);
    slot->rw = true;
    if (!slot->f && !write) { // read-only file
        slot->f = SD.open(fn, O_READ);
        slot->rw = false;
    }
    if (!slot->f)
        return NULL;
    strcpy(slot->name, fn);
    slot->used = fileCacheUsed = now;
    fileCacheOpen = true;
    return &slot->f;
}

/* Memory abstraction functions */
/*===============================================================================*/
uint16 _RamLoad(uint8 *filename, uint16 address, uint16 maxsize) {
    _sys_cacheclose();
    File f;
    uint16 bytesread = 0;

    if (f = SD.open((char *)filename, FILE_READ)) {
        while (f.available()) {
            _RamWrite(address++, f.read());
            bytesread++;
            if (maxsize && bytesread >= maxsize)
                break;
        }
        f.close();
    }
    return (bytesread);
}

/* Filesystem (disk) abstraction functions */
/*===============================================================================*/
File rootdir, userdir;
#define FOLDERCHAR '/'
#define FILEBASE "./"

typedef struct {
    uint8 dr;
    uint8 fn[8];
    uint8 tp[3];
    uint8 ex, s1, s2, rc;
    uint8 al[16];
    uint8 cr, r0, r1, r2;
} CPM_FCB;

typedef struct {
    uint8 dr;
    uint8 fn[8];
    uint8 tp[3];
    uint8 ex, s1, s2, rc;
    uint8 al[16];
} CPM_DIRENTRY;

static DirFat_t fileDirEntry;

bool _sys_exists(uint8 *filename) {
    _sys_cacheclose();
    return (SD.exists((const char *)filename));
}

File _sys_fopen_w(uint8 *filename) {
    _sys_cacheclose();
    return (SD.open((char *)filename, O_CREAT | O_WRITE));
}

int _sys_fputc(uint8 ch, File &f) {
    return (f.write(ch));
}

void _sys_fflush(File &f) {
    f.flush();
}

void _sys_fclose(File &f) {
    f.close();
}

// The disk activity LED: on during each SD access, then back to its idle
// level: off, or the level a CP/M program set on its pin (userio_port.h,
// port 1Ah). config.ini "disk_led = off" (or the web page) unhooks it from
// the disk: then only the program drives the pin.
static bool diskLedOn = true;
static uint8_t diskLedIdle = LOW ^ LEDinv;
static inline void diskLed(uint8_t v) {
    if (diskLedOn)
        digitalWrite(LED, v == (LOW ^ LEDinv) ? diskLedIdle : v);
}
static inline void diskLedSet(bool on) { // config.ini, web page
    diskLedOn = on;
    digitalWrite(LED, diskLedIdle);
}

static uint8 selectedDisk = 0; // last disk found by _sys_select (0 = none)

int _sys_select(uint8 *disk) {
    uint8 result = FALSE;
    File f;

    if (disk[0] == selectedDisk && disk[1] == 0)
        return (TRUE); // called for every record: the folder does not go away

    diskLed(HIGH ^ LEDinv);
    if (f = SD.open((char *)disk, O_READ)) {
        if (f.isDirectory())
            result = TRUE;
        f.close();
    }
    diskLed(LOW ^ LEDinv);
    if (result && disk[1] == 0)
        selectedDisk = disk[0];
    return (result);
}

long _sys_filesize(uint8 *filename) {
    _sys_cacheclose();
    long l = -1;
    File f;

    diskLed(HIGH ^ LEDinv);
    if (f = SD.open((char *)filename, O_RDONLY)) {
        l = f.size();
        f.close();
    }
    diskLed(LOW ^ LEDinv);
    return (l);
}

#ifdef CPM3
// Host file date stamps / attributes are not tracked on the Arduino SD backend.
// Returning 0 makes F_TIMEDATE report "no stamp" and files appear read/write.
unsigned long _sys_filemtime(uint8 *filename) {
    return (0);
}

uint8 _sys_isreadonly(uint8 *filename) {
    return (0);
}

// Truncate is not supported by the stock Arduino SD backend.
int _sys_truncate(uint8 *filename, long length) {
    return (-1);
}
#endif

int _sys_openfile(uint8 *filename) {
    _sys_cacheclose();
    File f;
    int result = 0;

    diskLed(HIGH ^ LEDinv);
    f = SD.open((char *)filename, O_READ);
    if (f) {
        f.dirEntry(&fileDirEntry);
        f.close();
        result = 1;
    }
    diskLed(LOW ^ LEDinv);
    return (result);
}

int _sys_makefile(uint8 *filename) {
    _sys_cacheclose();
    File f;
    int result = 0;

    diskLed(HIGH ^ LEDinv);
    f = SD.open((char *)filename, O_CREAT | O_WRITE);
    if (f) {
        f.close();
        result = 1;
    }
    diskLed(LOW ^ LEDinv);
    return (result);
}

int _sys_deletefile(uint8 *filename) {
    _sys_cacheclose();
    diskLed(HIGH ^ LEDinv);
    int result = SD.remove((char *)filename);
    diskLed(LOW ^ LEDinv);
    return (result);
}

int _sys_renamefile(uint8 *filename, uint8 *newname) {
    _sys_cacheclose();
    File f;
    int result = 0;

    diskLed(HIGH ^ LEDinv);
    f = SD.open((char *)filename, O_WRITE | O_APPEND);
    if (f) {
        if (f.rename((char *)newname)) {
            f.close();
            result = 1;
        }
    }
    diskLed(LOW ^ LEDinv);
    return (result);
}

#ifdef DEBUGLOG
void _sys_logbuffer(uint8 *buffer) {
    #ifdef CONSOLELOG
    puts((char *)buffer);
    #else
    File f;
    uint8 s = 0;
    while (*(buffer + s)) // Computes buffer size
        ++s;
    if (f = SD.open(LogName, O_CREAT | O_APPEND | O_WRITE)) {
        f.write(buffer, s);
        f.flush();
        f.close();
    }
    #endif
}
#endif

bool _sys_extendfile(char *fn, unsigned long fpos) {
    _sys_cacheclose();
    uint8 result = true;
    File f;
    unsigned long i;

    diskLed(HIGH ^ LEDinv);
    if (f = SD.open(fn, O_WRITE | O_APPEND)) {
        if (fpos > f.size()) {
            for (i = 0; i < f.size() - fpos; ++i) {
                if (f.write((uint8)0) != 1) {
                    result = false;
                    break;
                }
            }
        }
        f.close();
    } else {
        result = false;
    }
    diskLed(LOW ^ LEDinv);
    return (result);
}

// Reads record `fpos` into the DMA buffer (a short last record is padded
// with ^Z). Returns 0 = read, 1 = end of file or `seekerr` past it, 0x10 = no file.
static uint8 _sys_readrec(uint8 *filename, long fpos, bool random) {
    uint8 result;
    uint8 dmabuf[BlkSZ];

    diskLed(HIGH ^ LEDinv);
    File *f = _sys_cacheopen((char *)filename, false);
    if (!f) {
        result = 0x10;
    } else if (f->seek(fpos)) {
        memset(dmabuf, 0x1a, BlkSZ);
        int bytesread = f->read(&dmabuf[0], BlkSZ);
        if (bytesread > 0) {
            for (uint8 i = 0; i < BlkSZ; ++i)
                _RamWrite(dmaAddr + i, dmabuf[i]);
        }
        result = bytesread > 0 ? 0x00 : 0x01;
    } else if (!random) {
        result = 0x01;
    } else if (fpos >= 65536L * BlkSZ) {
        result = 0x06; // seek past 8MB (largest file size in CP/M)
    } else {
        long extSize = f->size();
        // round file size up to next full logical extent
        extSize = ExtSZ * ((extSize / ExtSZ) + ((extSize % ExtSZ) ? 1 : 0));
        if (fpos < extSize)
            result = 0x01; // reading unwritten data
        else
            result = 0x04; // seek to unwritten extent
    }
    diskLed(LOW ^ LEDinv);
    return (result);
}

// Writes the DMA buffer as record `fpos`; a gap after the end of the file is
// filled with zeros. Returns 0 = written, `seekerr`, 0xff = write error, 0x10 = no file.
static uint8 _sys_writerec(uint8 *filename, long fpos, uint8 seekerr) {
    uint8 result = 0x00;

    diskLed(HIGH ^ LEDinv);
    File *f = _sys_cacheopen((char *)filename, true);
    if (!f) {
        result = 0x10;
    } else {
        uint32_t size = f->size();
        if ((uint32_t)fpos > size) { // the file cannot seek past its end
            static const uint8 zeros[BlkSZ] = {0};
            if (!f->seek(size)) {
                result = seekerr;
            } else {
                while (size < (uint32_t)fpos) {
                    size_t n = (uint32_t)fpos - size < BlkSZ ? (uint32_t)fpos - size : BlkSZ;
                    if (f->write(zeros, n) != n) {
                        result = 0xff;
                        break;
                    }
                    size += n;
                }
            }
        }
        if (result == 0x00) {
            if (!f->seek(fpos))
                result = seekerr;
            else if (f->write(_RamSysAddr(dmaAddr), BlkSZ) != BlkSZ)
                result = 0xff;
        }
    }
    diskLed(LOW ^ LEDinv);
    return (result);
}

uint8 _sys_readseq(uint8 *filename, long fpos) {
    return (_sys_readrec(filename, fpos, false));
}

uint8 _sys_writeseq(uint8 *filename, long fpos) {
    return (_sys_writerec(filename, fpos, 0x01));
}

uint8 _sys_readrand(uint8 *filename, long fpos) {
    return (_sys_readrec(filename, fpos, true));
}

uint8 _sys_writerand(uint8 *filename, long fpos) {
    return (_sys_writerec(filename, fpos, 0x06));
}

static uint8 findNextDirName[13];
static uint16 fileRecords = 0;
static uint16 fileExtents = 0;
static uint16 fileExtentsUsed = 0;
static uint16 firstFreeAllocBlock;

uint8 _findnext(uint8 isdir) {
    _sys_cacheclose();
    File f;
    uint8 result = 0xff;
    bool isfile;
    uint32 bytes;

    diskLed(HIGH ^ LEDinv);
    if (allExtents && fileRecords) {
        _mockupDirEntry(0);
        result = 0;
    } else {
        while (f = userdir.openNextFile()) {
            f.getName((char *)&findNextDirName[0], 13);
            isfile = !f.isDirectory();
            bytes = f.size();
            f.dirEntry(&fileDirEntry);
            f.close();
            if (!isfile)
                continue;
            _HostnameToFCBname(findNextDirName, fcbname);
            if (match(fcbname, pattern)) {
                if (isdir) {
                    // account for host files that aren't multiples of the block size
                    // by rounding their bytes up to the next multiple of blocks
                    if (bytes & (BlkSZ - 1)) {
                        bytes = (bytes & ~(BlkSZ - 1)) + BlkSZ;
                    }
                    fileRecords = bytes / BlkSZ;
                    fileExtents = fileRecords / BlkEX + ((fileRecords & (BlkEX - 1)) ? 1 : 0);
                    fileExtentsUsed = 0;
                    firstFreeAllocBlock = firstBlockAfterDir;
                    _mockupDirEntry(0);
                } else {
                    fileRecords = 0;
                    fileExtents = 0;
                    fileExtentsUsed = 0;
                    firstFreeAllocBlock = firstBlockAfterDir;
                }
                _RamWrite(tmpFCB, filename[0] - '@');
                _HostnameToFCB(tmpFCB, findNextDirName);
                result = 0x00;
                break;
            }
        }
    }
    diskLed(LOW ^ LEDinv);
    return (result);
}

uint8 _findfirst(uint8 isdir) {
    _sys_cacheclose();
    uint8 path[4] = {'?', FOLDERCHAR, '?', 0};
    path[0] = filename[0];
    path[2] = filename[2];
    if (userdir)
        userdir.close();
    userdir = SD.open((char *)path); // Set directory search to start from the first position
    _HostnameToFCBname(filename, pattern);
    fileRecords = 0;
    fileExtents = 0;
    fileExtentsUsed = 0;
    return (_findnext(isdir));
}

uint8 _findnextallusers(uint8 isdir) {
    uint8 result = 0xFF;
    char dirname[13];
    bool done = false;

    while (!done) {
        while (!userdir) {
            userdir = rootdir.openNextFile();
            if (!userdir) {
                done = true;
                break;
            }
            userdir.getName(dirname, sizeof dirname);
            if (userdir.isDirectory() && strlen(dirname) == 1 && isxdigit(dirname[0])) {
                currFindUser = dirname[0] <= '9' ? dirname[0] - '0' : toupper(dirname[0]) - 'A' + 10;
                break;
            }
            userdir.close();
        }
        if (userdir) {
            result = _findnext(isdir);
            if (result) {
                userdir.close();
            } else {
                done = true;
            }
        } else {
            result = 0xFF;
            done = true;
        }
    }
    return result;
}

uint8 _findfirstallusers(uint8 isdir) {
    _sys_cacheclose();
    uint8 path[2] = {'?', 0};

    path[0] = filename[0];
    if (rootdir)
        rootdir.close();
    if (userdir)
        userdir.close();
    rootdir = SD.open((char *)path); // Set directory search to start from the first position
    strcpy((char *)pattern, "???????????");
    if (!rootdir)
        return 0xFF;
    fileRecords = 0;
    fileExtents = 0;
    fileExtentsUsed = 0;
    return (_findnextallusers(isdir));
}

uint8 _Truncate(char *filename, uint8 rc) {
    _sys_cacheclose();
    File f;
    int result = 0;

    diskLed(HIGH ^ LEDinv);
    f = SD.open((char *)filename, O_WRITE | O_APPEND);
    if (f) {
        if (f.truncate(rc * BlkSZ)) {
            f.close();
            result = 1;
        }
    }
    diskLed(LOW ^ LEDinv);
    return (result);
}

void _MakeUserDir() {
    uint8 dFolder = cDrive + 'A';
    uint8 uFolder = toupper(tohex(userCode));

    uint8 path[4] = {dFolder, FOLDERCHAR, uFolder, 0};

    diskLed(HIGH ^ LEDinv);
    SD.mkdir((char *)path);
    diskLed(LOW ^ LEDinv);
}

uint8 _sys_makedisk(uint8 drive) {
    _sys_cacheclose();
    uint8 result = 0;
    if (drive < 1 || drive > 16) {
        result = 0xff;
    } else {
        uint8 dFolder = drive + '@';
        uint8 disk[2] = {dFolder, 0};
        diskLed(HIGH ^ LEDinv);
        if (!SD.mkdir((char *)disk)) {
            result = 0xfe;
        } else {
            uint8 path[4] = {dFolder, FOLDERCHAR, '0', 0};
            SD.mkdir((char *)path);
        }
        diskLed(LOW ^ LEDinv);
    }

    return (result);
}

/* Hardware abstraction functions */
/*===============================================================================*/
void _HardwareInit(void) {
}

#ifdef WIFI_MODEM // modem_port.h: Hayes modem on Z80 ports 10h-13h
int modemOut(unsigned port, unsigned value);
int modemIn(unsigned port, unsigned *value);
#endif

#ifdef SOUND_SPEAKER // sound_port.h: speaker: ports 14h-19h (notes), A0h-A2h (YM2149)
int soundOut(unsigned port, unsigned value);
int soundIn(unsigned port, unsigned *value);
#endif

#ifdef USER_IO // userio_port.h: user GPIOs on ports 1Ah-1Dh
int userIoOut(unsigned port, unsigned value);
int userIoIn(unsigned port, unsigned *value);
#endif

void _HardwareOut(const uint32 Port, const uint32 Value) {
#ifdef WIFI_MODEM
    if (modemOut(Port, Value))
        return;
#endif
#ifdef SOUND_SPEAKER
    if (soundOut(Port, Value))
        return;
#endif
#ifdef USER_IO
    if (userIoOut(Port, Value))
        return;
#endif
}

uint32 _HardwareIn(const uint32 Port) {
    unsigned v;
#ifdef WIFI_MODEM
    if (modemIn(Port, &v))
        return v;
#endif
#ifdef SOUND_SPEAKER
    if (soundIn(Port, &v))
        return v;
#endif
#ifdef USER_IO
    if (userIoIn(Port, &v))
        return v;
#endif
    (void)v;
    return 0;
}

/* Console abstraction functions */
/*===============================================================================*/

#ifdef CONSOLE_TELNET // defined by the board file: console on a telnet server
#include "console_telnet.h"
#ifdef WIFI_MODEM
#include "modem_port.h"
#endif
#ifdef SOUND_SPEAKER
#include "sound_port.h"
#endif
#ifdef USER_IO
#include "userio_port.h"
#endif
#else

int _kbhit(void) {
    _sys_cacheidle();
    return (Serial.available());
}

uint8 _getch(void) {
    while (!Serial.available())
        _sys_cacheidle();
    return (Serial.read());
}

uint8 _getche(void) {
    uint8 ch = _getch();
    Serial.write(ch);
    return (ch);
}

void _putch(uint8 ch) {
    Serial.write(ch);
}

void _clrscr(void) {
    Serial.println("\e[H\e[J");
}

#endif // CONSOLE_TELNET

#endif
