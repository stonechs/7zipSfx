/* 单文件自解压启动 stub，基于 Igor Pavlov 的公有领域 SfxSetup.c。 */
#include "7z.h"
#include "7zCrc.h"
#include "CpuArch.h"
#include "SRC/sevenzip_single.h"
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
/* 极简构建省掉 CRC：在 stub 后的 overlay 中寻找 7z 签名。 */
#if defined(__GNUC__) || defined(__clang__)
/* x86 支持非对齐整数读取；aligned(1) 降低对齐要求，may_alias 避免别名优化假设。 */
typedef uint32_t SfxUnaligned32 __attribute__((aligned(1), may_alias));
typedef uint16_t SfxUnaligned16 __attribute__((aligned(1), may_alias));
#endif

static SRes ExtractOverlay(const Byte *view, size_t size, Byte **out, size_t *outSize,
    const uint8_t **fileName, size_t *fileNameSize)
{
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
#if defined(__GNUC__) || defined(__clang__)
    match = *(const SfxUnaligned32 *)(const void *)(view + i);
    tail = *(const SfxUnaligned16 *)(const void *)(view + i + 4);
#else
    memcpy(&match, view + i, sizeof(match));
    memcpy(&tail, view + i + 4, sizeof(tail));
#endif
    if (match == 0xAFBC7A37 && tail == 0x1C27)
    {
      result = sevenzip_extract_exe(view + i, size - i, out, outSize,
          fileName, fileNameSize);
      if (result == SZ_OK || result == SZ_ERROR_MEM)
        break;
    }
  }
  return result;
}
#endif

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
