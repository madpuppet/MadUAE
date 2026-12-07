//==================================================================================================================================
// MadUAE: the host side of hardfiles (HDF images): open the image, read and write its sectors. The Amiga side (RDB
// partitions, the uaehf.device the Amiga sees, booting) is the core's hardfile.cpp / filesys.cpp.
//
// Ported from od-unix/hardfile_host.cpp, with Win32 file calls in place of POSIX ones. Image files only: no physical
// drives (od-win32/hardfile_win32.cpp's raw disk access), so hdf_getnumharddrives() is always 0.
//==================================================================================================================================
#include "sysconfig.h"
#include "sysdeps.h"

#include <windows.h>

#include "options.h"
#include "filesys.h"
#include "hardfile_cache.h"
#include "zfile.h"
#include "maduae.h"

struct hardfilehandle
{
    HANDLE h;
    struct zfile* zf;           // compressed images (read only, through zfile)
};

// core paths are TCHAR (UTF-16 in this build)
static HANDLE OpenImage(const TCHAR* name, bool write)
{
    DWORD access = GENERIC_READ | (write ? GENERIC_WRITE : 0);
    DWORD share = FILE_SHARE_READ | (write ? 0 : FILE_SHARE_WRITE);
    return CreateFile(name, access, share, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
}

int hdf_init_target(void)
{
    return 1;
}

int hdf_open_target(struct hardfiledata* hfd, const TCHAR* name)
{
    if (!hfd || !name || !name[0])
        return 0;
    hdf_close_target(hfd);
    hfd->handle = xcalloc(hardfilehandle, 1);
    hfd->handle->h = INVALID_HANDLE_VALUE;
    hfd->cache = xcalloc(uae_u8, HDF_HOST_CACHE_SIZE);
    hfd->cache_valid = 0;
    hfd->flags = 0;

    // a read-only file (or one another program holds) opens read only
    hfd->handle->h = OpenImage(name, !hfd->ci.readonly);
    if (hfd->handle->h == INVALID_HANDLE_VALUE && !hfd->ci.readonly)
    {
        hfd->ci.readonly = true;
        hfd->handle->h = OpenImage(name, false);
    }
    if (hfd->handle->h == INVALID_HANDLE_VALUE)
    {
        write_log(_T("MadUAE: can't open hardfile '%s' (error %u)\n"), name, (unsigned)GetLastError());
        hdf_close_target(hfd);
        return 0;
    }

    LARGE_INTEGER size;
    if (!GetFileSizeEx(hfd->handle->h, &size))
    {
        hdf_close_target(hfd);
        return 0;
    }
    uae_u64 bytes = (uae_u64)size.QuadPart;

    if (bytes < 64 * 1024 * 1024 && hdf_compressed_name(name))
    {
        CloseHandle(hfd->handle->h);
        hfd->handle->h = INVALID_HANDLE_VALUE;
        hfd->handle->zf = zfile_fopen(name, _T("rb"), ZFD_NORMAL);
        if (!hfd->handle->zf)
        {
            hdf_close_target(hfd);
            return 0;
        }
        zfile_fseek(hfd->handle->zf, 0, SEEK_END);
        bytes = zfile_ftell(hfd->handle->zf);
        zfile_fseek(hfd->handle->zf, 0, SEEK_SET);
        hfd->ci.readonly = true;
    }

    hfd->physsize = hfd->virtsize = bytes;
    hfd->offset = 0;
    hfd->handle_valid = 1;
    if (hfd->ci.blocksize <= 0)
        hfd->ci.blocksize = 512;
    write_log(_T("MadUAE: hardfile '%s' %llu bytes%s\n"), name, (unsigned long long)bytes, hfd->ci.readonly ? _T(" (read only)") : _T(""));
    return 1;
}

int hdf_dup_target(struct hardfiledata* dhfd, const struct hardfiledata* shfd)
{
    if (!dhfd || !shfd)
        return 0;
    *dhfd = *shfd;
    dhfd->handle = NULL;
    dhfd->cache = NULL;
    return hdf_open_target(dhfd, shfd->ci.rootdir);
}

void hdf_close_target(struct hardfiledata* hfd)
{
    if (!hfd)
        return;
    if (hfd->handle)
    {
        if (hfd->handle->zf)
            zfile_fclose(hfd->handle->zf);
        if (hfd->handle->h != INVALID_HANDLE_VALUE)
            CloseHandle(hfd->handle->h);
        xfree(hfd->handle);
        hfd->handle = NULL;
    }
    xfree(hfd->cache);
    hfd->cache = NULL;
    hfd->cache_valid = 0;
    hfd->handle_valid = 0;
}

static int hdf_read_host(struct hardfiledata* hfd, void* buffer, uae_u64 offset, int len, uae_u32* error)
{
    uae_u64 pos = offset + hfd->offset;
    if (hfd->handle->zf)
    {
        if (zfile_fseek(hfd->handle->zf, pos, SEEK_SET))
        {
            *error = 45;
            return 0;
        }
        return (int)zfile_fread(buffer, 1, len, hfd->handle->zf);
    }
    OVERLAPPED ov = {};
    ov.Offset = (DWORD)pos;
    ov.OffsetHigh = (DWORD)(pos >> 32);
    DWORD got = 0;
    if (!ReadFile(hfd->handle->h, buffer, (DWORD)len, &got, &ov) && GetLastError() != ERROR_HANDLE_EOF)
    {
        *error = GetLastError();
        return 0;
    }
    return (int)got;
}

// a read or write for the Drives window
static void RecordOp(struct hardfiledata* hfd, int write, uae_u64 offset, int len)
{
    int unit = maduae_hd_unit_of(hfd->ci.rootdir);
    if (unit < 0)
        return;
    maduae_drive_op op = {};
    op.write = write;
    op.offset = offset;
    op.length = (uint32_t)len;
    maduae_drive_record(unit, &op);
}

int hdf_read_target(struct hardfiledata* hfd, void* buffer, uae_u64 offset, int len, uae_u32* error)
{
    if (!hfd || !hfd->handle || !hfd->handle_valid)
    {
        if (error)
            *error = 45;
        return 0;
    }
    RecordOp(hfd, 0, offset, len);
    return hdf_read_cached(hfd, buffer, offset, len, error, hdf_read_host);
}

int hdf_write_target(struct hardfiledata* hfd, void* buffer, uae_u64 offset, int len, uae_u32* error)
{
    if (error)
        *error = 0;
    if (!hfd || hfd->ci.readonly || !hfd->handle || hfd->handle->h == INVALID_HANDLE_VALUE)
    {
        if (error)
            *error = ERROR_WRITE_PROTECT;
        return 0;
    }
    if (!hdf_check_bounds(hfd, offset, len))
    {
        if (error)
            *error = 45;
        return 0;
    }
    hfd->cache_valid = 0;
    RecordOp(hfd, 1, offset, len);
    uae_u64 pos = offset + hfd->offset;
    OVERLAPPED ov = {};
    ov.Offset = (DWORD)pos;
    ov.OffsetHigh = (DWORD)(pos >> 32);
    DWORD done = 0;
    if (!WriteFile(hfd->handle->h, buffer, (DWORD)len, &done, &ov))
    {
        if (error)
            *error = GetLastError();
        return 0;
    }
    return (int)done;
}

int hdf_resize_target(struct hardfiledata* hfd, uae_u64 newsize)
{
    if (!hfd || !hfd->handle || hfd->handle->h == INVALID_HANDLE_VALUE || hfd->ci.readonly)
        return 0;
    LARGE_INTEGER li;
    li.QuadPart = (LONGLONG)newsize;
    if (!SetFilePointerEx(hfd->handle->h, li, NULL, FILE_BEGIN) || !SetEndOfFile(hfd->handle->h))
        return 0;
    hfd->physsize = newsize;
    hfd->cache_valid = 0;
    return 1;
}

int hdf_getnumharddrives(void)
{
    return 0;
}

TCHAR* hdf_getnameharddrive(int index, int flags, int* sectorsize, int* dangerousdrive, uae_u32* outflags)
{
    static TCHAR empty[1];
    if (sectorsize)
        *sectorsize = 512;
    if (dangerousdrive)
        *dangerousdrive = 0;
    if (outflags)
        *outflags = 0;
    empty[0] = 0;
    return empty;
}
