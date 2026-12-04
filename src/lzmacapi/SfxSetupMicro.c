/* 单文件自解压启动 stub，基于 Igor Pavlov 的公有领域 SfxSetup.c。 */
#include "7z.h"
#include "7zCrc.h"
#include "7zFile.h"
#include "CpuArch.h"
#include "SRC/sevenzip_single.h"
#include <stdlib.h>

#ifndef SFX_NO_CRC
/* 非极简构建：扫描文件头，并用 StartHeader CRC 确认 7z 起点。 */
static Bool SeekArchive(CSzFile *file)
{
  Byte buffer[4096];
  size_t carry = 0;
  Int64 base = 0;
  while (base <= (1 << 22))
  {
    size_t count = sizeof(buffer) - carry;
    size_t i, scan;
    if (File_Read(file, buffer + carry, &count) || count == 0)
      break;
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
        return File_Seek(file, &base, SZ_SEEK_SET) == 0;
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
static SRes ExtractOverlay(const Byte *view, size_t size, Byte **out, size_t *outSize,
    uint16_t *fileName, size_t nameCapacity, size_t *fileNameSize)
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
    if (view[i] == '7' && memcmp(view + i, "7z\xbc\xaf\x27\x1c", k7zSignatureSize) == 0)
    {
      result = sevenzip_extract_exe(view + i, size - i, out, outSize,
          fileName, nameCapacity, fileNameSize);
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

static int RunExe(WCHAR *path)
{
  /* 用 ShellExecute 启动解压出的程序并等待结束，返回子进程退出码。 */
  SHELLEXECUTEINFOW launch = {0};
  DWORD code = 1;
  launch.cbSize = sizeof(launch);
  launch.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_DDEWAIT;
  launch.lpFile = path;
  {
    WCHAR *args = GetCommandLineW();
    WCHAR quote = *args == L'"' ? *args++ : 0;
    while (*args && (quote ? *args != quote : *args != L' ' && *args != L'\t'))
      ++args;
    if (quote && *args)
      ++args;
    while (*args == L' ' || *args == L'\t')
      ++args;
    launch.lpParameters = *args ? args : NULL;
  }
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
  uint16_t exe_name[MAX_PATH];
  CSzFile archive;
  HANDLE mapping = NULL;
  const Byte *view = NULL;
#ifndef SFX_NO_CRC
  Int64 offset = 0;
#endif
  UInt64 fileSize;
  Byte *buffer = NULL;
  size_t size, exe_name_size;
  int code = 1;
  SRes result;
  /* 打开当前 SFX 自身；7z 数据以 overlay 形式附加在同一个文件后面。 */
  DWORD len = GetModuleFileNameW(NULL, path, MAX_PATH);
  if (len == 0 || len >= MAX_PATH || InFile_OpenW(&archive, path))
    return code;
  code = 2;
#ifndef SFX_NO_CRC
  CrcGenerateTable();
  if (!SeekArchive(&archive) || File_Seek(&archive, &offset, SZ_SEEK_CUR) ||
      File_GetLength(&archive, &fileSize) || (UInt64)offset >= fileSize ||
      fileSize > (1u << 30))
#else
  /* 映射整个 EXE，解码器从签名位置读取附加的 7z 数据。 */
  if (File_GetLength(&archive, &fileSize) || !fileSize || fileSize > (1u << 30))
#endif
    goto cleanup;
  mapping = CreateFileMappingW(archive.handle, NULL, PAGE_READONLY, 0, 0, NULL);
  if (!mapping)
    goto cleanup;
  view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
  if (!view)
    goto cleanup;
#ifndef SFX_NO_CRC
  result = sevenzip_extract_exe(view + (size_t)offset,
      (size_t)(fileSize - offset), &buffer, &size,
      exe_name, MAX_PATH, &exe_name_size);
#else
  result = ExtractOverlay(view, (size_t)fileSize, &buffer, &size,
      exe_name, MAX_PATH, &exe_name_size);
#endif
  UnmapViewOfFile(view);
  code = 64 + result;
  if (result != SZ_OK)
    goto cleanup;
  code = 4;
  if (CreateTempDir(path))
  {
    CSzFile output;
    size_t dirLen = wcslen(path);
    /* 文件名来自 7z FilesInfo/Name；解析器已限制为不含路径分隔符的 .exe。 */
    if (exe_name_size && dirLen + exe_name_size + 1 < MAX_PATH)
    {
      path[dirLen] = L'\\';
      memcpy(path + dirLen + 1, exe_name, (exe_name_size + 1) * sizeof(WCHAR));
      output.handle = CreateFileW(path, GENERIC_WRITE, 0, NULL,
          CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
      if (output.handle != INVALID_HANDLE_VALUE)
      {
        size_t written = size;
        WRes writeResult = File_Write(&output, buffer, &written);
        WRes closeResult = File_Close(&output);
        if (!writeResult && !closeResult && written == size)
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
  if (mapping)
    CloseHandle(mapping);
  File_Close(&archive);
  return code;
}
