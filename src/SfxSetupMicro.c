/* 单文件自解压启动 stub，基于 Igor Pavlov 的公有领域 SfxSetup.c。 */
#include <windows.h>

int APIENTRY WinMain(HINSTANCE, HINSTANCE, LPSTR, int);

#ifndef SFX_MICRO_FIXED
/* 全功能版的入口 shim：Crinkler 转入此处，再调用原始 WinMain。 */
__declspec(noreturn) void __cdecl SfxEntry(void)
{
  int result = WinMain(GetModuleHandleW(NULL), NULL, NULL, SW_SHOWDEFAULT);
  ExitProcess((UINT)result);
}
#endif

#ifndef SFX_ENTRY_ONLY
#include "7z.h"
#include "7zCrc.h"
#include "CpuArch.h"
#include "sevenzip_single.h"
#include <stdlib.h>

#ifndef SFX_NO_CRC
/* 非极简构建：扫描文件头，并用 StartHeader CRC 确认 7z 起点。 */
static Bool SeekArchive(HANDLE file, Int64 *archiveOffset)
{
  Byte buffer[4096];
  size_t carry = 0;
  Int64 base = 0;
  while (base <= (1 << 22))
  {
    size_t count = sizeof(buffer) - carry;
    size_t i, scan;
    DWORD bytesRead = 0;
    if (!ReadFile(file, buffer + carry, (DWORD)count, &bytesRead, NULL) ||
        bytesRead == 0)
      break;
    count = bytesRead;
    count += carry;
    if (count < k7zStartHeaderSize)
      break;
    scan = count - k7zStartHeaderSize + 1;
    for (i = 0; i < scan && base + i <= (1 << 22); ++i)
    {
      const Byte *p = buffer + i;
      if (*p == '7' && memcmp(p, "7z\xbc\xaf\x27\x1c", k7zSignatureSize) == 0 &&
          CrcCalc(p + 12, 20) == GetUi32(p + 8))
      {
        base += i;
        *archiveOffset = base;
        return True;
      }
    }
    base += scan;
    carry = count - scan;
    memmove(buffer, buffer + scan, carry);
  }
  return False;
}
#else
/* 极简构建可以固定附加数据偏移，省掉签名扫描。 */
static SRes ExtractOverlay(const Byte *view, size_t size, Byte **out, size_t *outSize,
    const uint8_t **fileName, size_t *fileNameSize)
{
#ifdef SFX_FIXED_OVERLAY
#ifdef SFX_DEBUG
  if (size <= SFX_FIXED_OVERLAY)
    return SZ_ERROR_NO_ARCHIVE;
#else
  (void)size;
#endif
  return sevenzip_extract_exe(view + SFX_FIXED_OVERLAY,
      size - SFX_FIXED_OVERLAY, out, outSize, fileName, fileNameSize);
#else
  size_t i, limit;
  SRes result = SZ_ERROR_NO_ARCHIVE;
  if (size < k7zStartHeaderSize)
    return result;
  limit = size - k7zStartHeaderSize;
  if (limit > (1u << 22))
    limit = 1u << 22;
  for (i = 0; i <= limit; ++i)
  {
    uint32_t match;
    uint16_t tail;
    memcpy(&match, view + i, sizeof(match));
    memcpy(&tail, view + i + 4, sizeof(tail));
    if (match == 0xAFBC7A37 && tail == 0x1C27)
    {
      result = sevenzip_extract_exe(view + i, size - i, out, outSize,
          fileName, fileNameSize);
      if (result == SZ_OK || result == SZ_ERROR_MEM)
        break;
    }
  }
  return result;
#endif
}
#endif

#ifndef SFX_MICRO_FIXED
static Bool CreateTempDir(WCHAR *path)
{
  WCHAR temp[MAX_PATH];
  DWORD len = GetTempPathW(MAX_PATH, temp);
  /* GetTempFileNameW 原子占用一个唯一名字；删除临时文件后将其改作目录。 */
  if (len == 0 || len >= MAX_PATH ||
      !GetTempFileNameW(temp, L"7z", 0, path) || !DeleteFileW(path))
    return False;
  return CreateDirectoryW(path, NULL) ? True : False;
}

#ifdef SFX_ARGUMENTS
static WCHAR *GetSfxParameters(void)
{
  WCHAR *args = GetCommandLineW();
  WCHAR quote = *args == L'"' ? *args++ : 0;
  while (*args && (quote ? *args != quote : *args != L' ' && *args != L'\t'))
    ++args;
  if (quote && *args)
    ++args;
  while (*args == L' ' || *args == L'\t')
    ++args;
  return *args ? args : NULL;
}
#endif

static int RunExe(WCHAR *path)
{
  /* 用 ShellExecute 启动解压出的程序并等待结束，返回子进程退出码。 */
  SHELLEXECUTEINFOW launch = {0};
  DWORD code = 1;
  launch.cbSize = sizeof(launch);
  launch.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_DDEWAIT;
  launch.lpFile = path;
#ifdef SFX_ARGUMENTS
  launch.lpParameters = GetSfxParameters();
#endif
  launch.nShow = SW_SHOWNORMAL;
  if (ShellExecuteExW(&launch) && launch.hProcess)
  {
    if (WaitForSingleObject(launch.hProcess, INFINITE) == WAIT_OBJECT_0)
      GetExitCodeProcess(launch.hProcess, &code);
    CloseHandle(launch.hProcess);
  }
  return (int)code;
}
#endif

#ifndef SFX_MICRO_FIXED
int APIENTRY WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command, int show)
{
  WCHAR path[MAX_PATH];
  const uint8_t *exe_name = NULL;
  HANDLE file;
  HANDLE mapping = NULL;
  const Byte *view = NULL;
#ifndef SFX_NO_CRC
  Int64 offset = 0;
#endif
  DWORD fileSize;
  Byte *buffer = NULL;
  size_t size, exe_name_size;
  int code = 1;
  SRes result;
  /* 打开当前 SFX 自身；7z 数据以 overlay 形式附加在同一个文件后面。 */
  DWORD len = GetModuleFileNameW(NULL, path, MAX_PATH);
  if (len == 0 || len >= MAX_PATH)
    return code;
  file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
  if (file == INVALID_HANDLE_VALUE)
    return code;
  code = 2;
  /* 本 SFX 限制在 1 GiB 内，直接取 GetFileSize 的低 32 位即可。 */
  fileSize = GetFileSize(file, NULL);
  if (fileSize == INVALID_FILE_SIZE || !fileSize || fileSize > (1u << 30))
    goto cleanup;
#ifndef SFX_NO_CRC
  CrcGenerateTable();
  if (!SeekArchive(file, &offset) || (UInt64)offset >= fileSize)
    goto cleanup;
#endif
  /* 映射整个 EXE，解码器从签名位置读取附加的 7z 数据。 */
  mapping = CreateFileMappingW(file, NULL, PAGE_READONLY, 0, 0, NULL);
  if (!mapping)
    goto cleanup;
  view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
  if (!view)
    goto cleanup;
#ifndef SFX_NO_CRC
  result = sevenzip_extract_exe(view + (size_t)offset,
      (size_t)(fileSize - offset), &buffer, &size,
      &exe_name, &exe_name_size);
#else
  result = ExtractOverlay(view, (size_t)fileSize, &buffer, &size,
      &exe_name, &exe_name_size);
#endif
  code = 64 + result;
  if (result != SZ_OK)
    goto cleanup;
  code = 4;
  if (CreateTempDir(path))
  {
    HANDLE output;
    size_t dirLen = wcslen(path);
    /* 文件名来自 7z FilesInfo/Name；解析器已限制为不含路径分隔符的 .exe。 */
    if (exe_name_size && dirLen + exe_name_size + 1 < MAX_PATH)
    {
      path[dirLen] = L'\\';
      memcpy(path + dirLen + 1, exe_name, (exe_name_size + 1) * sizeof(WCHAR));
      UnmapViewOfFile(view);
      view = NULL;
      output = CreateFileW(path, GENERIC_WRITE, 0, NULL,
          CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
      if (output != INVALID_HANDLE_VALUE)
      {
        DWORD written = 0;
        BOOL writeResult = size <= MAXDWORD && WriteFile(output, buffer, (DWORD)size,
            &written, NULL);
        CloseHandle(output);
        if (writeResult && written == size)
          code = RunExe(path);
        DeleteFileW(path);
      }
    }
    path[dirLen] = 0;
    RemoveDirectoryW(path);
  }
cleanup:
  /* 成功或失败都释放输出缓冲、映射句柄和当前 SFX 的文件句柄。 */
  free(buffer);
  if (view)
    UnmapViewOfFile(view);
  if (mapping)
    CloseHandle(mapping);
  CloseHandle(file);
  return code;
}
#else
/* 极简 Release 路径：专用单文件容器、固定 overlay、CreateProcess 启动。 */
__declspec(noreturn) void __cdecl SfxEntry(void)
{
  WCHAR path[MAX_PATH];
  const uint8_t *exe_name;
  HANDLE file, mapping, output;
  const Byte *view;
  DWORD fileSize, dirLen, childCode = 0;
  DWORD written;
  Byte *buffer;
  size_t size, exe_name_size;
  SRes result;

#ifdef SFX_DEBUG
  if (!GetModuleFileNameW(NULL, path, MAX_PATH))
    ExitProcess(1);
#else
  GetModuleFileNameW(NULL, path, MAX_PATH);
#endif
  file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
#ifdef SFX_DEBUG
  if (file == INVALID_HANDLE_VALUE)
    ExitProcess(1);
#endif
  fileSize = GetFileSize(file, NULL);
  mapping = CreateFileMappingW(file, NULL, PAGE_READONLY, 0, 0, NULL);
#ifdef SFX_DEBUG
  if (!mapping)
    ExitProcess(1);
#endif
  view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
#ifdef SFX_DEBUG
  if (!view)
    ExitProcess(1);
#endif
  result = ExtractOverlay(view, fileSize, &buffer, &size,
      &exe_name, &exe_name_size);
#ifdef SFX_DEBUG
  if (result != SZ_OK)
    ExitProcess((UINT)(64 + result));
  if (!buffer || !exe_name)
    ExitProcess(64 + SZ_ERROR_MEM);
#endif

  dirLen = GetTempPathW(MAX_PATH, path);
#ifdef SFX_DEBUG
  if (!dirLen || dirLen >= MAX_PATH ||
      !GetTempFileNameW(path, L"7z", 0, path) || !DeleteFileW(path) ||
      !CreateDirectoryW(path, NULL))
    ExitProcess(1);
#else
  GetTempFileNameW(path, L"7z", 0, path);
  DeleteFileW(path);
  CreateDirectoryW(path, NULL);
#endif
  while (path[dirLen]) ++dirLen; /* 文件名的十六进制部分长度不固定。 */
  path[dirLen] = L'\\';
  {
    WCHAR *dst = path + dirLen + 1;
    const WCHAR *src = (const WCHAR *)exe_name;
    do { *dst++ = *src; } while (*src++);
  }
  output = CreateFileW(path, GENERIC_WRITE, 0, NULL,
      CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
#ifdef SFX_DEBUG
  if (output == INVALID_HANDLE_VALUE)
    ExitProcess(100 + GetLastError());
#endif
  WriteFile(output, buffer, (DWORD)size, &written, NULL);
  CloseHandle(output);

  {
    STARTUPINFOW si = {0};
    PROCESS_INFORMATION pi;
    si.cb = sizeof(si);
#ifdef SFX_DEBUG
    if (!CreateProcessW(path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
      ExitProcess(1);
#else
    CreateProcessW(path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
#endif
    WaitForSingleObject(pi.hProcess, INFINITE);
#ifndef SFX_NO_CHILD_EXIT_CODE
    GetExitCodeProcess(pi.hProcess, &childCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
#endif
  }
  DeleteFileW(path);
  path[dirLen] = 0;
  RemoveDirectoryW(path);
#ifdef SFX_NO_CHILD_EXIT_CODE
  ExitProcess(0);
#else
  ExitProcess(childCode);
#endif
}
#endif
#endif
