// main.cpp
#include <nana/gui.hpp>
#include <nana/gui/widgets/button.hpp>
#include <nana/gui/widgets/label.hpp>
#include <nana/gui/widgets/combox.hpp>
#include <nana/gui/timer.hpp>
#include <windows.h>
#include <shlwapi.h>
#include <thread>
#include <atomic>
#include <string>
#include <vector>
#include <algorithm>
#include <nana/gui/widgets/textbox.hpp>

#pragma comment(lib, "Shlwapi.lib")

std::atomic<DWORD> task_exit_code{0};
std::atomic<bool> is_task_running{false};
std::atomic<bool> task_success{false};

std::wstring GetExeDir() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);
    PathRemoveFileSpecW(path);
    return std::wstring(path) + L"\\";
}

void RunWorkerAsync(const std::wstring& action, const std::wstring& drive) {
    is_task_running = true;
    
    std::wstring exePath = GetExeDir() + L"LimbusWorker.exe";
    std::wstring cmd = L"\"" + exePath + L"\" " + action + L" " + drive;
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');

    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {0};
    
    BOOL res = CreateProcessW(NULL, cmdBuf.data(), NULL, NULL, FALSE, 
                              CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    
    if (res) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD exitCode;
        GetExitCodeProcess(pi.hProcess, &exitCode);
        task_exit_code = exitCode;  // 添加这行
        task_success = (exitCode == 0);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    } else {
        task_exit_code = 1;  // 添加这行，设置错误码
        task_success = false;
    }
    
    is_task_running = false;
}

// 确认操作对话框
bool ConfirmAction(nana::form& parent, const std::string& action_text) {
    using namespace nana;

    // 1. 计算屏幕中心位置
    int x = 0;
    int y = 0;

    // 2. 创建对话框
    form confirm_dlg(parent, nana::API::make_center(400, 180));
    confirm_dlg.caption("操作确认");
    confirm_dlg.bgcolor(colors::white);

    // 禁用主窗口
    parent.enabled(false);

    // 确保对话框关闭时重新启用主窗口
    confirm_dlg.events().destroy([&](const arg_destroy&) {
        parent.enabled(true);
    });

    // 提示信息
    label lbl_msg{ confirm_dlg, rectangle{20, 0, 360, 120} };
    lbl_msg.caption("即将执行:" + action_text + "\n请输入 YES 以确认操作:");
    lbl_msg.text_align(align::center, align_v::center);

    // 输入框
    textbox input_box{ confirm_dlg, rectangle{50, 80, 300, 30} };
    input_box.focus();

    bool confirmed = false;

    // 确认按钮
    button btn_ok{ confirm_dlg, rectangle{130, 120, 80, 30} };
    btn_ok.caption("确认");
    btn_ok.events().click([&]() {
        std::string input = input_box.text();
        std::transform(input.begin(), input.end(), input.begin(), ::toupper);
        
        if (input == "YES") {
            confirmed = true;
            parent.enabled(true);
            confirm_dlg.close();
        } else {
            nana::msgbox mb(confirm_dlg, "请输入 YES 以确认操作");
            mb.icon(nana::msgbox::icon_warning);
            mb();
            input_box.select(true);
            input_box.focus();
        }
    });

    // 取消按钮
    button btn_cancel{ confirm_dlg, rectangle{220, 120, 80, 30} };
    btn_cancel.caption("取消");
    btn_cancel.events().click([&]() {
        parent.enabled(true);
        confirm_dlg.close();
    });

    // 显示窗口并强制居中
    confirm_dlg.show();
    confirm_dlg.move({x, y, 400, 180});

    // 使用局部 Windows 消息循环等待窗口关闭
    MSG msg;
    HWND hDlg = reinterpret_cast<HWND>(confirm_dlg.native_handle());
    while (IsWindowVisible(hDlg)) {
        if (GetMessage(&msg, NULL, 0, 0)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }

    return confirmed;
}

int main() {
    using namespace nana;

    form fm;
    fm.caption("Limbus 数据迁移工具");
    fm.size({ 400, 200 });
    fm.bgcolor(colors::white);

    label lbl_drive{ fm, rectangle{ 20, 20, 80, 30 } };
    lbl_drive.caption("目标盘符:");

    combox cmb_drive{ fm, rectangle{ 100, 20, 150, 30 } };

    // 检测并添加存在的盘符
    bool found_drive = false;
    for (char c = 'D'; c <= 'Z'; ++c) {
        std::string drive_str = std::string(1, c) + ":\\";
        if (GetDriveTypeA(drive_str.c_str()) != DRIVE_NO_ROOT_DIR) {
            cmb_drive.push_back(std::string(1, c) + ":");
            found_drive = true;
        }
    }

    if (!found_drive) {
        cmb_drive.push_back("无可用的盘符");
        cmb_drive.enabled(false);
    } else {
        cmb_drive.option(0);
    }

    button btn_migrate{ fm, rectangle{ 20, 70, 170, 40 } };
    btn_migrate.caption("迁移数据到目标盘");

    button btn_restore{ fm, rectangle{ 210, 70, 170, 40 } };
    btn_restore.caption("恢复数据到原位置");

    if (!found_drive) {
        btn_migrate.enabled(false);
        btn_restore.enabled(false);
    }

    label lbl_status{ fm, rectangle{ 20, 130, 360, 30 } };
    lbl_status.caption("就绪。");
    lbl_status.text_align(align::left, align_v::center);

    timer tm;
    tm.interval(std::chrono::milliseconds(200));
    tm.elapse([&]() {
        if (!is_task_running) {
            tm.stop();
            btn_migrate.enabled(true);
            btn_restore.enabled(true);
            if (task_exit_code == 2) {
            // 存在真实文件夹冲突
                lbl_status.caption("部分恢复失败：存在真实文件夹冲突。");
                lbl_status.fgcolor(colors::orange);
                nana::msgbox mb_warn(fm, "检测到目标位置存在真实文件夹（非符号链接）。\n"
                                     "为安全起见，已跳过这些文件夹的恢复。\n"
                                     "请手动检查并处理后再重试。\n\n"
                                     "详细信息请查看 worker.log。");
                mb_warn.icon(nana::msgbox::icon_warning);
                mb_warn();
            }
            else if (task_exit_code == 4) {
                lbl_status.caption("操作未执行：未找到需要恢复的备份数据。");
                lbl_status.fgcolor(colors::orange);
                nana::msgbox mb_warn(fm, "未找到任何需要恢复的备份数据。\n"
                                         "请确认：\n"
                                         "1. 是否已经执行过“迁移数据”操作。\n"
                                         "2. 选择的盘符是否是之前迁移数据的目标盘。");
                mb_warn.icon(nana::msgbox::icon_warning);
                mb_warn();
            }
            else if (task_exit_code == 3) {
                // 未找到源目录
                lbl_status.caption("操作未执行：未找到需要迁移的目录。");
                lbl_status.fgcolor(colors::orange);
                nana::msgbox mb_warn(fm, "未找到任何需要迁移的源目录。\n"
                                         "请确认：\n"
                                         "1. 游戏是否已经安装并至少运行过一次。\n"
                                         "2. 数据是否已经被迁移过（原位置已是符号链接）。");
                mb_warn.icon(nana::msgbox::icon_warning);
                mb_warn();
            }
            else if (task_success) {
                lbl_status.caption("操作成功完成！请查看 worker.log。");
                lbl_status.fgcolor(colors::dark_green);
                nana::msgbox mb_success(fm, "操作成功完成！\n详细日志请查看同目录下的 worker.log。");
                mb_success.icon(nana::msgbox::icon_information);
                mb_success();
            } else {
                lbl_status.caption("操作失败，请查看 worker.log 排查原因。");
                lbl_status.fgcolor(colors::red);
                nana::msgbox mb_error(fm, "操作失败！\n请查看同目录下的 worker.log 获取详细错误信息。");
                mb_error.icon(nana::msgbox::icon_error);
                mb_error();
            }
        }
    });

    std::thread worker_thread;

    auto start_task = [&](const std::string& action) {
        if (is_task_running || !found_drive) return;

        auto idx = cmb_drive.option();
        std::string selected_text = cmb_drive.text(idx);
        
        if (selected_text.empty()) {
            nana::msgbox mb_error1(fm, "错误，请选择有效的盘符！");
            mb_error1.icon(nana::msgbox::icon_error);
            mb_error1();
            return;
        }

        std::wstring drive(1, static_cast<wchar_t>(selected_text[0]));
        drive += L":";

        std::string action_text = (action == "migrate") ? "迁移数据到 " + selected_text : "恢复数据到原位置";
        if (!ConfirmAction(fm, action_text)) {
            return; // 用户取消或输入错误
        }

        lbl_status.caption(action_text + "数据到 " + selected_text + "，正在完成操作，请稍后...");
        lbl_status.fgcolor(colors::orange); // 橙色表示进行中
        
        btn_migrate.enabled(false);
        btn_restore.enabled(false);
        
        tm.start();
        std::wstring waction(action.begin(), action.end());
        
        if (worker_thread.joinable()) {
            worker_thread.join();
        }
        
        worker_thread = std::thread(RunWorkerAsync, waction, drive);
    };

    btn_migrate.events().click([&] { start_task("migrate"); });
    btn_restore.events().click([&] { start_task("restore"); });

    fm.events().destroy([&](const arg_destroy&) {
        if (worker_thread.joinable()) {
            worker_thread.join();
        }
    });

    fm.show();
    exec();
    
    if (worker_thread.joinable()) {
        worker_thread.join();
    }
    
    return 0;
}