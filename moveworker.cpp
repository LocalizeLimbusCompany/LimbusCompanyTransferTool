// moveworker.cpp
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <string>
#include <vector>
#include <fstream>
#include <iostream>
#include <filesystem>
namespace fs = std::filesystem;

#pragma comment(lib, "Shell32.lib")
#pragma comment(lib, "Shlwapi.lib")

// 获取磁盘剩余空间（返回字节数）
ULONGLONG GetFreeSpaceBytes(const std::wstring& rootPath) {
    ULARGE_INTEGER freeBytesAvailable, totalBytes, totalFreeBytes;
    if (!GetDiskFreeSpaceExW(rootPath.c_str(), &freeBytesAvailable, &totalBytes, &totalFreeBytes))
        return 0; 
    return totalFreeBytes.QuadPart;
}

// 计算文件夹总大小（返回字节数）
ULONGLONG GetFolderSizeBytes(const std::wstring& path) {
    ULONGLONG size = 0;
    std::error_code ec;
    
    auto it = fs::recursive_directory_iterator(path, fs::directory_options::skip_permission_denied, ec);
    if (ec) return 0; 

    auto end = fs::recursive_directory_iterator();
    while (it != end) {
        std::error_code status_ec;
        auto status = it->status(status_ec);
        
        if (!status_ec && fs::is_regular_file(status)) {
            std::error_code size_ec;
            auto fsize = fs::file_size(it->path(), size_ec);
            if (!size_ec) {
                size += fsize;
            }
        }
        
        it.increment(ec);
        if (ec) {
            ec.clear(); 
        }
    }
    return size;
}

// RAII 封装的日志类
class Logger {
    std::ofstream logFile;  // 窄字符流
public:
    Logger(const std::wstring& path) 
        : logFile(std::filesystem::path(path), std::ios::out | std::ios::trunc) 
    {}

    ~Logger() {
        if (logFile.is_open()) logFile.close();
    }

    void Log(const std::wstring& msg) {
        if (!logFile.is_open()) return;
        // 将宽字符串转为 UTF-8
        int len = WideCharToMultiByte(CP_UTF8, 0, msg.c_str(), -1, nullptr, 0, nullptr, nullptr);
        if (len > 0) {
            std::string utf8(len - 1, 0);  // 不含结尾 null
            WideCharToMultiByte(CP_UTF8, 0, msg.c_str(), -1, &utf8[0], len, nullptr, nullptr);
            logFile << utf8 << std::endl;
        }
    }
};

std::wstring GetExeDir() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);
    PathRemoveFileSpecW(path);
    return std::wstring(path) + L"\\";
}

bool PathExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES);
}

bool IsDirectory(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY));
}

bool IsSymLink(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0);
}

std::wstring GetParentDir(const std::wstring& path) {
    auto pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return L"";
    return path.substr(0, pos);
}

bool MoveFolder(const std::wstring& src, const std::wstring& dst) {
    std::wstring dstParent = GetParentDir(dst);
    if (!dstParent.empty()) {
        SHCreateDirectoryExW(NULL, dstParent.c_str(), NULL);
    }

    std::wstring from = src;  from.push_back(L'\0');
    std::wstring to   = dst;  to.push_back(L'\0');

    SHFILEOPSTRUCTW op = {0};
    op.wFunc = FO_MOVE;
    op.pFrom = from.c_str();
    op.pTo   = to.c_str();
    op.fFlags = FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT | FOF_NOCONFIRMMKDIR;
    return SHFileOperationW(&op) == 0;
}

bool DeleteFolder(const std::wstring& path) {
    std::wstring from = path;
    from.push_back(L'\0');
    SHFILEOPSTRUCTW op = {0};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    return SHFileOperationW(&op) == 0;
}

bool CreateSymLink(const std::wstring& link, const std::wstring& target) {
    return CreateSymbolicLinkW(link.c_str(), target.c_str(), SYMBOLIC_LINK_FLAG_DIRECTORY) != 0;
}

bool DeleteSymLink(const std::wstring& link) {
    return RemoveDirectoryW(link.c_str()) != 0;
}

int wmain(int argc, wchar_t* argv[]) {
    Logger logger(GetExeDir() + L"worker.log");
    logger.Log(L"工作进程已启动。");

    if (argc < 3) {
        logger.Log(L"错误：参数无效。用法：LimbusWorker.exe [migrate|restore] [盘符]");
        return 1; 
    }

    std::wstring action = argv[1];
    std::wstring drive = argv[2];
    if (drive.length() == 1) drive += L":";
    drive = drive.substr(0, 1) + L":";
    
    std::wstring baseTarget = drive + L"\\MoveData\\";
    std::wstring userProfile = _wgetenv(L"USERPROFILE");
    if (userProfile.empty()) { 
        logger.Log(L"错误：未找到 USERPROFILE 环境变量。"); 
        return 1; // 无需手动 close
    }
    
    struct Folder { std::wstring src; std::wstring rel; };
    std::vector<Folder> folders = {
        { userProfile + L"\\AppData\\LocalLow\\ProjectMoon\\LimbusCompany", L"LimbusCompanyData\\LimbusCompany" },
        { userProfile + L"\\AppData\\LocalLow\\Unity", L"UnityData\\Unity" }
    };

    bool success = true;

    if (action == L"migrate") {
        logger.Log(L"操作：迁移数据至" + drive);
        
        bool has_valid_source = false;
        for (const auto& f : folders) {
            if (IsDirectory(f.src) && !IsSymLink(f.src)) {
                has_valid_source = true;
                break;
            }
        }
        
        if (!has_valid_source) {
            logger.Log(L"错误：未找到任何需要迁移的源目录。请确认游戏是否已安装运行过，或数据是否已被迁移。");
            return 3;
        }

        ULONGLONG totalSizeBytes = 0;
        for (const auto& f : folders) {
            if (IsDirectory(f.src) && !IsSymLink(f.src)) {
                totalSizeBytes += GetFolderSizeBytes(f.src);
            }
        }

        std::wstring driveRoot = drive + L"\\";
        ULONGLONG freeSpaceBytes = GetFreeSpaceBytes(driveRoot);
        ULONGLONG requiredSpace = totalSizeBytes + (totalSizeBytes / 10); 

        logger.Log(L"所需空间: " + std::to_wstring(totalSizeBytes / 1024 / 1024) + L" MB");
        logger.Log(L"可用空间: " + std::to_wstring(freeSpaceBytes / 1024 / 1024) + L" MB");

        if (freeSpaceBytes < requiredSpace) {
            logger.Log(L"错误：目标磁盘空间不足！");
            logger.Log(L"工作进程结束。结果：失败");
            return 1;
        }
        logger.Log(L"空间检查通过。");
        
        for (const auto& f : folders) {
            if (!IsDirectory(f.src)) {
                logger.Log(L"跳过（目录不存在）: " + f.src);
                continue;
            }
            if (IsSymLink(f.src)) {
                logger.Log(L"跳过（已是符号链接）: " + f.src);
                continue;
            }

            std::wstring dst = baseTarget + f.rel;
            logger.Log(L"正在移动： " + f.src + L" -> " + dst);
            if (!MoveFolder(f.src, dst)) { 
                logger.Log(L"移动失败！"); 
                success = false; 
                continue; 
            }
            
            logger.Log(L"正在创建符号链接： " + f.src + L" -> " + dst);
            if (!CreateSymLink(f.src, dst)) { 
                logger.Log(L"符号链接创建失败！(需要管理员权限或开启开发者模式)"); 
                success = false; 
            } else { 
                logger.Log(L"成功"); 
            }
        }
    } 
    else if (action == L"restore") {
        logger.Log(L"操作：从 " + drive + L" 恢复数据");
        bool has_real_folder_conflict = false; 
        bool has_backup_data = false;
        for (const auto& f : folders) {
            std::wstring src = baseTarget + f.rel;
            if (!IsDirectory(src)) {
                logger.Log(L"跳过（备份不存在）: " + src);
                continue;
            }
            has_backup_data = true;

            if (PathExists(f.src)) {
                if (IsSymLink(f.src)) {
                    logger.Log(L"正在删除符号链接: " + f.src);
                    DeleteSymLink(f.src);
                } else {
                    logger.Log(L"警告: 在 " + f.src + L" 处存在真实文件夹。为安全起见，跳过处理。请手动处理。");
                    has_real_folder_conflict = true;
                    success = false;
                    continue; 
                }
            }
            
            logger.Log(L"正在移动: " + src + L" -> " + f.src);
            if (!MoveFolder(src, f.src)) { 
                logger.Log(L"移动失败！"); 
                success = false; 
            } else { 
                logger.Log(L"移动成功。"); 
            }
        }
        
        if (!has_backup_data) {
            logger.Log(L"错误: 未找到任何需要恢复的备份数据。");
            logger.Log(L"工作进程结束。结果：失败（未找到备份数据）");
            return 4;
        }

        if (has_real_folder_conflict) {
            logger.Log(L"工作进程结束。结果：失败（检测到真实文件夹冲突）");
            return 2;
        }
    } 
    else {
        logger.Log(L"错误: 未知操作。");
        return 1;
    }

    logger.Log(L"工作进程结束。结果： " + std::wstring(success ? L"成功" : L"失败"));
    return success ? 0 : 1;
}