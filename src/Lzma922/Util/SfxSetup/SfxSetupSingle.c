/* Single executable SFX, based on Igor Pavlov's public-domain SfxSetup.c. */
#include "../../7z.h"
#include "../../7zAlloc.h"
#include "../../7zCrc.h"
#include "../../7zFile.h"
#include "../../CpuArch.h"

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
      if (*p == '7' && memcmp(p, k7zSignature, k7zSignatureSize) == 0 &&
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

static Bool CreateTempDir(WCHAR *path)
{
  DWORD len = GetTempPathW(MAX_PATH, path);
  DWORD id = GetTickCount() ^ (GetCurrentProcessId() << 16);
  unsigned attempt;
  if (len == 0 || len > MAX_PATH - 24)
    return False;
  path[len++] = L'7';
  path[len++] = L'z';
  path[len + 8] = 0;
  for (attempt = 0; attempt < 100; ++attempt, ++id)
  {
    unsigned i;
    for (i = 0; i < 8; ++i)
      path[len + i] = L"0123456789abcdef"[(id >> (28 - i * 4)) & 15];
    if (CreateDirectoryW(path, NULL))
      return True;
    if (GetLastError() != ERROR_ALREADY_EXISTS)
      break;
  }
  return False;
}

static Bool IsSingleExe(const CSzArEx *db)
{
  WCHAR name[MAX_PATH];
  size_t len, i;
  if (db->db.NumFiles != 1 || db->db.Files[0].IsDir || !db->db.Files[0].HasStream)
    return False;
  len = SzArEx_GetFileNameUtf16(db, 0, NULL);
  if (len < 6 || len > MAX_PATH)
    return False;
  SzArEx_GetFileNameUtf16(db, 0, name);
  for (i = 0; i + 1 < len; ++i)
    if (name[i] == L'/' || name[i] == L'\\' || name[i] == L':')
      return False;
  return name[len - 5] == L'.' && (name[len - 4] | 32) == L'e' &&
      (name[len - 3] | 32) == L'x' && (name[len - 2] | 32) == L'e';
}

static int RunExe(WCHAR *path)
{
  const WCHAR *args = GetCommandLineW();
  SHELLEXECUTEINFOW launch = {0};
  DWORD code = 1;
  Bool quoted = False;
  while (*args)
  {
    if (*args == L'"')
      quoted = !quoted;
    else if (!quoted && (*args == L' ' || *args == L'\t'))
      break;
    ++args;
  }
  launch.cbSize = sizeof(launch);
  launch.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_DDEWAIT;
  launch.lpFile = path;
  launch.lpParameters = args;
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
  CFileInStream archive;
  CLookToRead look;
  CSzArEx db;
  ISzAlloc alloc = { SzAlloc, SzFree };
  ISzAlloc temp = { SzAllocTemp, SzFreeTemp };
  UInt32 block = (UInt32)-1;
  Byte *buffer = NULL;
  size_t bufferSize = 0, offset, size;
  int code = 1;
  SRes result;
  DWORD len = GetModuleFileNameW(NULL, path, MAX_PATH);
  if (len == 0 || len >= MAX_PATH || InFile_OpenW(&archive.file, path))
    return code;
  CrcGenerateTable();
  FileInStream_CreateVTable(&archive);
  LookToRead_CreateVTable(&look, False);
  look.realStream = &archive.s;
  LookToRead_Init(&look);
  SzArEx_Init(&db);
  code = 2;
  if (!SeekArchive(&archive.file))
    goto cleanup;
  result = SzArEx_Open(&db, &look.s, &alloc, &temp);
  code = 32 + result;
  if (result != SZ_OK)
    goto cleanup;
  code = 3;
  if (!IsSingleExe(&db))
    goto cleanup;
  result = SzArEx_Extract(&db, &look.s, 0, &block, &buffer, &bufferSize,
      &offset, &size, &alloc, &temp);
  code = 64 + result;
  if (result != SZ_OK)
    goto cleanup;
  code = 4;
  if (CreateTempDir(path))
  {
    CSzFile output;
    size_t dirLen = wcslen(path);
    memcpy(path + dirLen, L"\\setup.exe", sizeof(L"\\setup.exe"));
    output.handle = CreateFileW(path, GENERIC_WRITE, 0, NULL,
        CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (output.handle != INVALID_HANDLE_VALUE)
    {
      size_t written = size;
      WRes writeResult = File_Write(&output, buffer + offset, &written);
      WRes closeResult = File_Close(&output);
      if (!writeResult && !closeResult && written == size)
        code = RunExe(path);
      DeleteFileW(path);
    }
    path[dirLen] = 0;
    RemoveDirectoryW(path);
  }
cleanup:
  IAlloc_Free(&alloc, buffer);
  SzArEx_Free(&db, &alloc);
  File_Close(&archive.file);
  return code;
}
