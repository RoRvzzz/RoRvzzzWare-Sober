#include <win_file.h>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <string>
#include <vector>

namespace
{
thread_local DWORD t_lastError = 0;

DWORD MapErrno(int e)
{
    switch (e)
    {
    case 0:
        return ERROR_SUCCESS;
    case ENOENT:
        return ERROR_FILE_NOT_FOUND;
    case ENOTDIR:
        return ERROR_PATH_NOT_FOUND;
    case EACCES:
    case EPERM:
    case EROFS:
        return ERROR_ACCESS_DENIED;
    case EEXIST:
        return ERROR_ALREADY_EXISTS;
    case ENOTEMPTY:
        return ERROR_DIR_NOT_EMPTY;
    case EBADF:
        return ERROR_INVALID_HANDLE;
    case ENOMEM:
        return ERROR_NOT_ENOUGH_MEMORY;
    case EBUSY:
    case ETXTBSY:
        return ERROR_SHARING_VIOLATION;
    default:
        return ERROR_INVALID_PARAMETER;
    }
}

BOOL Fail()
{
    t_lastError = MapErrno(errno);
    return FALSE;
}

constexpr uint32_t kFileMagic = 0x46494C45; 
constexpr uint32_t kFindMagic = 0x46494E44; 

struct FileHandle
{
    uint32_t magic = kFileMagic;
    int fd = -1;
};

struct FindHandle
{
    uint32_t magic = kFindMagic;
    DIR* dir = nullptr;
    std::string dirPath;
    std::wstring pattern; 
};

FileHandle* AsFile(HANDLE h)
{
    if (!h || h == INVALID_HANDLE_VALUE)
        return nullptr;
    auto* f = static_cast<FileHandle*>(h);
    return f->magic == kFileMagic ? f : nullptr;
}

FindHandle* AsFind(HANDLE h)
{
    if (!h || h == INVALID_HANDLE_VALUE)
        return nullptr;
    auto* f = static_cast<FindHandle*>(h);
    return f->magic == kFindMagic ? f : nullptr;
}

bool DecodeUtf8(const char* s, size_t n, std::wstring& out, bool strict)
{
    out.clear();
    for (size_t i = 0; i < n;)
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        uint32_t cp = 0;
        size_t len = 0;
        if (c < 0x80)
            cp = c, len = 1;
        else if ((c & 0xE0) == 0xC0)
            cp = c & 0x1F, len = 2;
        else if ((c & 0xF0) == 0xE0)
            cp = c & 0x0F, len = 3;
        else if ((c & 0xF8) == 0xF0)
            cp = c & 0x07, len = 4;
        else
        {
            if (strict)
                return false;
            out.push_back(0xFFFD);
            ++i;
            continue;
        }
        if (i + len > n)
        {
            if (strict)
                return false;
            out.push_back(0xFFFD);
            break;
        }
        bool bad = false;
        for (size_t k = 1; k < len; ++k)
        {
            const unsigned char cc = static_cast<unsigned char>(s[i + k]);
            if ((cc & 0xC0) != 0x80)
            {
                bad = true;
                break;
            }
            cp = (cp << 6) | (cc & 0x3F);
        }
        const bool overlong = (len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000);
        if (bad || overlong || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        {
            if (strict)
                return false;
            out.push_back(0xFFFD);
            ++i;
            continue;
        }
        out.push_back(static_cast<wchar_t>(cp));
        i += len;
    }
    return true;
}

void EncodeUtf8(const wchar_t* s, size_t n, std::string& out)
{
    out.clear();
    for (size_t i = 0; i < n; ++i)
    {
        uint32_t cp = static_cast<uint32_t>(s[i]);
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            cp = 0xFFFD;
        if (cp < 0x80)
            out.push_back(static_cast<char>(cp));
        else if (cp < 0x800)
        {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
        else if (cp < 0x10000)
        {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
        else
        {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
}

bool WildMatch(const wchar_t* pat, const wchar_t* str)
{
    
    if (!*pat)
        return !*str;
    if (*pat == L'*')
        return WildMatch(pat + 1, str) || (*str && WildMatch(pat, str + 1));
    if (*str && (*pat == L'?' || *pat == *str))
        return WildMatch(pat + 1, str + 1);
    return false;
}

bool FillFind(FindHandle* f, WIN32_FIND_DATAW* data)
{
    while (dirent* e = ::readdir(f->dir))
    {
        std::wstring name;
        DecodeUtf8(e->d_name, std::strlen(e->d_name), name, false);
        if (!WildMatch(f->pattern.c_str(), name.c_str()))
            continue;
        std::memset(data, 0, sizeof(*data));
        struct stat st{};
        const std::string full = f->dirPath + "/" + e->d_name;
        if (::stat(full.c_str(), &st) == 0)
        {
            data->dwFileAttributes = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
            const unsigned long long sz = static_cast<unsigned long long>(st.st_size);
            data->nFileSizeLow = static_cast<DWORD>(sz & 0xFFFFFFFFu);
            data->nFileSizeHigh = static_cast<DWORD>(sz >> 32);
        }
        else
        {
            data->dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
        }
        const size_t n = std::min(name.size(), static_cast<size_t>(MAX_PATH - 1));
        std::wmemcpy(data->cFileName, name.data(), n);
        data->cFileName[n] = L'\0';
        return true;
    }
    return false;
}
} 

std::string sober_wide_to_posix(const wchar_t* path)
{
    std::string out;
    if (!path)
        return out;
    EncodeUtf8(path, std::wcslen(path), out);
    for (char& c : out)
        if (c == '\\')
            c = '/';
    return out;
}

DWORD GetLastError()
{
    return t_lastError;
}

void SetLastError(DWORD code)
{
    t_lastError = code;
}

int MultiByteToWideChar(UINT, DWORD flags, const char* src, int srcLen, wchar_t* dst, int dstLen)
{
    if (!src)
        return SetLastError(ERROR_INVALID_PARAMETER), 0;
    const bool nulTerminated = srcLen < 0;
    const size_t n = nulTerminated ? std::strlen(src) + 1 : static_cast<size_t>(srcLen);
    std::wstring w;
    if (!DecodeUtf8(src, n, w, (flags & MB_ERR_INVALID_CHARS) != 0))
        return SetLastError(1113  ), 0;
    if (dstLen == 0)
        return static_cast<int>(w.size());
    if (!dst || w.size() > static_cast<size_t>(dstLen))
        return SetLastError(122  ), 0;
    std::wmemcpy(dst, w.data(), w.size());
    
    return static_cast<int>(w.size());
}

int WideCharToMultiByte(UINT, DWORD, const wchar_t* src, int srcLen, char* dst, int dstLen, const char*, BOOL* usedDefault)
{
    if (usedDefault)
        *usedDefault = FALSE;
    if (!src)
        return SetLastError(ERROR_INVALID_PARAMETER), 0;
    const size_t n = srcLen < 0 ? std::wcslen(src) + 1 : static_cast<size_t>(srcLen);
    std::string s;
    EncodeUtf8(src, n, s);
    if (dstLen == 0)
        return static_cast<int>(s.size());
    if (!dst || s.size() > static_cast<size_t>(dstLen))
        return SetLastError(122), 0;
    std::memcpy(dst, s.data(), s.size());
    return static_cast<int>(s.size());
}

DWORD GetFullPathNameW(const wchar_t* path, DWORD bufferLen, wchar_t* buffer, wchar_t** filePart)
{
    if (!path || !*path)
        return SetLastError(ERROR_INVALID_PARAMETER), 0;
    std::wstring p(path);
    for (wchar_t& c : p)
        if (c == L'\\')
            c = L'/';
    if (p[0] != L'/')
    {
        char cwd[4096];
        if (!::getcwd(cwd, sizeof(cwd)))
            return Fail(), 0;
        std::wstring wcwd;
        DecodeUtf8(cwd, std::strlen(cwd), wcwd, false);
        p = wcwd + L"/" + p;
    }
    
    std::vector<std::wstring> parts;
    size_t i = 0;
    while (i <= p.size())
    {
        const size_t j = p.find(L'/', i);
        const std::wstring seg = p.substr(i, j == std::wstring::npos ? std::wstring::npos : j - i);
        if (seg == L"..")
        {
            if (!parts.empty())
                parts.pop_back();
        }
        else if (!seg.empty() && seg != L".")
        {
            parts.push_back(seg);
        }
        if (j == std::wstring::npos)
            break;
        i = j + 1;
    }
    
    
    std::wstring out;
    for (const auto& s : parts)
        out += L"\\" + s;
    if (out.empty())
        out = L"\\";
    if (out.size() + 1 > bufferLen || !buffer)
        return static_cast<DWORD>(out.size() + 1); 
    std::wmemcpy(buffer, out.c_str(), out.size() + 1);
    if (filePart)
    {
        wchar_t* slash = std::wcsrchr(buffer, L'\\');
        *filePart = (slash && slash[1]) ? slash + 1 : nullptr;
    }
    return static_cast<DWORD>(out.size());
}

DWORD GetFileAttributesW(const wchar_t* path)
{
    struct stat st{};
    if (::stat(sober_wide_to_posix(path).c_str(), &st) != 0)
        return Fail(), INVALID_FILE_ATTRIBUTES;
    DWORD a = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    if (!(st.st_mode & S_IWUSR))
        a |= FILE_ATTRIBUTE_READONLY;
    return a;
}

BOOL SetFileAttributesW(const wchar_t* path, DWORD attributes)
{
    
    const std::string p = sober_wide_to_posix(path);
    struct stat st{};
    if (::stat(p.c_str(), &st) != 0)
        return Fail();
    mode_t m = st.st_mode & 07777;
    m = (attributes & FILE_ATTRIBUTE_READONLY) ? (m & ~static_cast<mode_t>(0222)) : (m | S_IWUSR);
    return ::chmod(p.c_str(), m) == 0 ? TRUE : Fail();
}

BOOL CreateDirectoryW(const wchar_t* path, void*)
{
    return ::mkdir(sober_wide_to_posix(path).c_str(), 0755) == 0 ? TRUE : Fail();
}

BOOL RemoveDirectoryW(const wchar_t* path)
{
    return ::rmdir(sober_wide_to_posix(path).c_str()) == 0 ? TRUE : Fail();
}

BOOL DeleteFileW(const wchar_t* path)
{
    const std::string p = sober_wide_to_posix(path);
    struct stat st{};
    if (::lstat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode))
        return SetLastError(ERROR_ACCESS_DENIED), FALSE; 
    return ::unlink(p.c_str()) == 0 ? TRUE : Fail();
}

BOOL MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD flags)
{
    const std::string a = sober_wide_to_posix(from), b = sober_wide_to_posix(to);
    if (!(flags & MOVEFILE_REPLACE_EXISTING) && ::access(b.c_str(), F_OK) == 0)
        return SetLastError(ERROR_ALREADY_EXISTS), FALSE;
    return ::rename(a.c_str(), b.c_str()) == 0 ? TRUE : Fail();
}

BOOL CopyFileW(const wchar_t* from, const wchar_t* to, BOOL failIfExists)
{
    const std::string a = sober_wide_to_posix(from), b = sober_wide_to_posix(to);
    const int in = ::open(a.c_str(), O_RDONLY | O_CLOEXEC);
    if (in < 0)
        return Fail();
    const int out = ::open(b.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC | (failIfExists ? O_EXCL : O_TRUNC), 0644);
    if (out < 0)
    {
        const BOOL r = Fail();
        ::close(in);
        return r;
    }
    char buf[65536];
    BOOL ok = TRUE;
    for (;;)
    {
        const ssize_t r = ::read(in, buf, sizeof(buf));
        if (r == 0)
            break;
        if (r < 0)
        {
            if (errno == EINTR)
                continue;
            ok = Fail();
            break;
        }
        ssize_t off = 0;
        while (off < r)
        {
            const ssize_t w = ::write(out, buf + off, static_cast<size_t>(r - off));
            if (w < 0)
            {
                if (errno == EINTR)
                    continue;
                ok = Fail();
                break;
            }
            off += w;
        }
        if (!ok)
            break;
    }
    ::close(in);
    ::close(out);
    return ok;
}

int SHCreateDirectoryExW(void*, const wchar_t* path, void*)
{
    const std::string p = sober_wide_to_posix(path);
    if (p.empty())
        return static_cast<int>(ERROR_INVALID_PARAMETER);
    struct stat st{};
    if (::stat(p.c_str(), &st) == 0)
        return static_cast<int>(S_ISDIR(st.st_mode) ? ERROR_ALREADY_EXISTS : ERROR_FILE_EXISTS);
    std::string cur;
    for (size_t i = 0; i < p.size(); ++i)
    {
        cur.push_back(p[i]);
        if ((p[i] == '/' && i != 0) || i + 1 == p.size())
            if (::mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST)
                return static_cast<int>(MapErrno(errno));
    }
    return static_cast<int>(ERROR_SUCCESS);
}

HANDLE CreateFileW(const wchar_t* path, DWORD access, DWORD, void*, DWORD disposition, DWORD, HANDLE)
{
    int flags = O_CLOEXEC;
    if ((access & GENERIC_READ) && (access & GENERIC_WRITE))
        flags |= O_RDWR;
    else if (access & GENERIC_WRITE)
        flags |= O_WRONLY;
    else
        flags |= O_RDONLY;
    switch (disposition)
    {
    case CREATE_NEW:
        flags |= O_CREAT | O_EXCL;
        break;
    case CREATE_ALWAYS:
        flags |= O_CREAT | O_TRUNC;
        break;
    case OPEN_ALWAYS:
        flags |= O_CREAT;
        break;
    case TRUNCATE_EXISTING:
        flags |= O_TRUNC;
        break;
    case OPEN_EXISTING:
    default:
        break;
    }
    const std::string p = sober_wide_to_posix(path);
    struct stat st{};
    if (::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode))
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    const int fd = ::open(p.c_str(), flags, 0644);
    if (fd < 0)
    {
        Fail();
        return INVALID_HANDLE_VALUE;
    }
    auto* h = new FileHandle();
    h->fd = fd;
    SetLastError(ERROR_SUCCESS);
    return h;
}

BOOL ReadFile(HANDLE h, void* buffer, DWORD toRead, DWORD* read, void*)
{
    FileHandle* f = AsFile(h);
    if (read)
        *read = 0;
    if (!f)
        return SetLastError(ERROR_INVALID_HANDLE), FALSE;
    for (;;)
    {
        const ssize_t r = ::read(f->fd, buffer, toRead);
        if (r < 0 && errno == EINTR)
            continue;
        if (r < 0)
            return Fail();
        if (read)
            *read = static_cast<DWORD>(r);
        return TRUE;
    }
}

BOOL WriteFile(HANDLE h, const void* buffer, DWORD toWrite, DWORD* written, void*)
{
    FileHandle* f = AsFile(h);
    if (written)
        *written = 0;
    if (!f)
        return SetLastError(ERROR_INVALID_HANDLE), FALSE;
    for (;;)
    {
        const ssize_t w = ::write(f->fd, buffer, toWrite);
        if (w < 0 && errno == EINTR)
            continue;
        if (w < 0)
            return Fail();
        if (written)
            *written = static_cast<DWORD>(w);
        return TRUE;
    }
}

BOOL SetFilePointerEx(HANDLE h, LARGE_INTEGER distance, LARGE_INTEGER* newPos, DWORD method)
{
    FileHandle* f = AsFile(h);
    if (!f)
        return SetLastError(ERROR_INVALID_HANDLE), FALSE;
    const int whence = method == FILE_END ? SEEK_END : method == FILE_CURRENT ? SEEK_CUR : SEEK_SET;
    const off_t r = ::lseek(f->fd, static_cast<off_t>(distance.QuadPart), whence);
    if (r < 0)
        return Fail();
    if (newPos)
        newPos->QuadPart = static_cast<long long>(r);
    return TRUE;
}

BOOL SetEndOfFile(HANDLE h)
{
    FileHandle* f = AsFile(h);
    if (!f)
        return SetLastError(ERROR_INVALID_HANDLE), FALSE;
    const off_t pos = ::lseek(f->fd, 0, SEEK_CUR);
    if (pos < 0)
        return Fail();
    return ::ftruncate(f->fd, pos) == 0 ? TRUE : Fail();
}

BOOL GetFileSizeEx(HANDLE h, LARGE_INTEGER* size)
{
    FileHandle* f = AsFile(h);
    if (!f || !size)
        return SetLastError(ERROR_INVALID_HANDLE), FALSE;
    struct stat st{};
    if (::fstat(f->fd, &st) != 0)
        return Fail();
    size->QuadPart = static_cast<long long>(st.st_size);
    return TRUE;
}

BOOL FlushFileBuffers(HANDLE h)
{
    FileHandle* f = AsFile(h);
    if (!f)
        return SetLastError(ERROR_INVALID_HANDLE), FALSE;
    return ::fsync(f->fd) == 0 ? TRUE : Fail();
}

BOOL CloseHandle(HANDLE h)
{
    if (FileHandle* f = AsFile(h))
    {
        ::close(f->fd);
        f->magic = 0;
        delete f;
        return TRUE;
    }
    return SetLastError(ERROR_INVALID_HANDLE), FALSE;
}

HANDLE FindFirstFileW(const wchar_t* pattern, WIN32_FIND_DATAW* data)
{
    if (!pattern || !data)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    std::wstring p(pattern);
    for (wchar_t& c : p)
        if (c == L'\\')
            c = L'/';
    const size_t slash = p.rfind(L'/');
    std::wstring dir = slash == std::wstring::npos ? L"." : p.substr(0, slash);
    if (dir.empty())
        dir = L"/";
    std::wstring glob = slash == std::wstring::npos ? p : p.substr(slash + 1);
    if (glob == L"*.*")
        glob = L"*"; 

    auto* f = new FindHandle();
    f->dirPath = sober_wide_to_posix(dir.c_str());
    f->pattern = glob;
    f->dir = ::opendir(f->dirPath.c_str());
    if (!f->dir)
    {
        Fail();
        delete f;
        return INVALID_HANDLE_VALUE;
    }
    if (!FillFind(f, data))
    {
        ::closedir(f->dir);
        delete f;
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    return f;
}

BOOL FindNextFileW(HANDLE h, WIN32_FIND_DATAW* data)
{
    FindHandle* f = AsFind(h);
    if (!f)
        return SetLastError(ERROR_INVALID_HANDLE), FALSE;
    if (!FillFind(f, data))
        return SetLastError(ERROR_NO_MORE_FILES), FALSE;
    return TRUE;
}

BOOL FindClose(HANDLE h)
{
    FindHandle* f = AsFind(h);
    if (!f)
        return SetLastError(ERROR_INVALID_HANDLE), FALSE;
    ::closedir(f->dir);
    f->magic = 0;
    delete f;
    return TRUE;
}

HANDLE GetProcessHeap()
{
    static int token;
    return &token;
}

void* HeapAlloc(HANDLE, DWORD, size_t bytes)
{
    return std::malloc(bytes ? bytes : 1);
}

BOOL HeapFree(HANDLE, DWORD, void* mem)
{
    std::free(mem);
    return TRUE;
}

int wcscpy_s(wchar_t* dst, size_t dstCount, const wchar_t* src)
{
    if (!dst || !dstCount)
        return EINVAL;
    if (!src)
        return dst[0] = L'\0', EINVAL;
    const size_t n = std::wcslen(src);
    if (n >= dstCount)
        return dst[0] = L'\0', ERANGE;
    std::wmemcpy(dst, src, n + 1);
    return 0;
}

int strcpy_s(char* dst, size_t dstCount, const char* src)
{
    if (!dst || !dstCount)
        return EINVAL;
    if (!src)
        return dst[0] = '\0', EINVAL;
    const size_t n = std::strlen(src);
    if (n >= dstCount)
        return dst[0] = '\0', ERANGE;
    std::memcpy(dst, src, n + 1);
    return 0;
}

int vswprintf_msvc(wchar_t* dst, size_t dstCount, const wchar_t* fmt, va_list ap)
{
    
    std::wstring f;
    for (const wchar_t* p = fmt; *p; ++p)
    {
        f.push_back(*p);
        if (*p != L'%')
            continue;
        ++p;
        if (*p == L'%')
        {
            f.push_back(*p);
            continue;
        }
        
        while (*p && std::wcschr(L"-+ #0123456789.*", *p))
            f.push_back(*p++);
        bool hasLen = false;
        while (*p && std::wcschr(L"hlLqjzt", *p))
        {
            hasLen = true;
            f.push_back(*p++);
        }
        if (!*p)
            break;
        if (!hasLen && (*p == L's' || *p == L'c'))
        {
            f.push_back(L'l');
            f.push_back(*p);
        }
        else if (!hasLen && (*p == L'S' || *p == L'C'))
        {
            f.push_back(*p == L'S' ? L's' : L'c');
        }
        else
        {
            f.push_back(*p);
        }
    }
    const int r = std::vswprintf(dst, dstCount, f.c_str(), ap);
    if (r < 0 && dst && dstCount)
        dst[0] = L'\0';
    return r;
}

int swprintf_s(wchar_t* dst, size_t dstCount, const wchar_t* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int r = vswprintf_msvc(dst, dstCount, fmt, ap);
    va_end(ap);
    return r;
}

int _wcsnicmp(const wchar_t* a, const wchar_t* b, size_t n)
{
    for (size_t i = 0; i < n; ++i)
    {
        const wint_t ca = std::towlower(static_cast<wint_t>(a[i]));
        const wint_t cb = std::towlower(static_cast<wint_t>(b[i]));
        if (ca != cb)
            return ca < cb ? -1 : 1;
        if (!ca)
            return 0;
    }
    return 0;
}
