#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include "pipeline.h"
#include "gui_layout.h"
#include <algorithm>
#include <cwctype>
#include <deque>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <uxtheme.h>

#pragma comment(lib, "Comctl32.lib")
#pragma comment(lib, "Shell32.lib")
#pragma comment(lib, "Ole32.lib")
#pragma comment(lib, "Uuid.lib")
#pragma comment(lib, "UxTheme.lib")

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace
{
    enum ControlId { Add = 101, Remove, Clear, ChooseOutput, Start, OpenOutput,
        FileList, OutputPath, Status, ProgressBar, Log, ResultList };
    constexpr UINT_PTR RefreshTimer = 1;

    std::wstring Wide(const std::string& text)
    {
        if (text.empty()) return {};
        UINT codePage = CP_UTF8;
        int count = MultiByteToWideChar(codePage, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
        // Some CRT filesystem diagnostics use the local Windows encoding.
        if (!count) { codePage = CP_ACP; count = MultiByteToWideChar(codePage, 0, text.data(), static_cast<int>(text.size()), nullptr, 0); }
        std::wstring result(count, L'\0');
        MultiByteToWideChar(codePage, 0, text.data(), static_cast<int>(text.size()), result.data(), count);
        return result;
    }

    struct App
    {
        HWND window = nullptr;
        HWND title = nullptr, subtitle = nullptr, fileLabel = nullptr, countLabel = nullptr;
        HWND add = nullptr, remove = nullptr, clear = nullptr, files = nullptr;
        HWND outputLabel = nullptr, outputPath = nullptr, choose = nullptr;
        HWND start = nullptr, open = nullptr, status = nullptr, progress = nullptr;
        HWND logLabel = nullptr, log = nullptr, resultsLabel = nullptr, results = nullptr;
        HFONT font = nullptr, titleFont = nullptr;
        HFONT sectionFont = nullptr;
        HBRUSH backgroundBrush = CreateSolidBrush(RGB(237,242,247));
        HBRUSH whiteBrush = CreateSolidBrush(RGB(255,255,255));
        HBRUSH logBrush = CreateSolidBrush(RGB(23,43,71));
        HIMAGELIST rowHeight = nullptr;
        UINT dpi = 96;
        std::vector<fs::path> inputs;
        fs::path destination;
        bool busy = false;
        std::thread worker;
        std::mutex eventsMutex;
        std::deque<GenerationProgress> events;
        std::optional<GenerationResult> finished;

        int U(int value) const { return MulDiv(value, static_cast<int>(dpi), 96); }
        ~App()
        {
            if (worker.joinable()) worker.join();
            if (font) DeleteObject(font);
            if (titleFont) DeleteObject(titleFont);
            if (sectionFont) DeleteObject(sectionFont);
            if (rowHeight) ImageList_Destroy(rowHeight);
            DeleteObject(backgroundBrush); DeleteObject(whiteBrush); DeleteObject(logBrush);
        }

        HWND Control(const wchar_t* type, const wchar_t* text, DWORD style, int id = 0, DWORD ex = 0)
        {
            HWND child = CreateWindowExW(ex, type, text, WS_CHILD | WS_VISIBLE | style,
                0, 0, 10, 10, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
            if (!child) throw std::runtime_error("无法创建界面控件");
            return child;
        }

        void Fonts()
        {
            HFONT previous = font, previousTitle = titleFont, previousSection = sectionFont;
            font = CreateFontW(-U(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            titleFont = CreateFontW(-U(25), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            sectionFont = CreateFontW(-U(14), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
                SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(child == title ? titleFont : font), TRUE);
            if (previous) DeleteObject(previous);
            if (previousTitle) DeleteObject(previousTitle);
            for (HWND label : {fileLabel, outputLabel, resultsLabel, logLabel})
                SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(sectionFont), TRUE);
            if (previousSection) DeleteObject(previousSection);
            auto oldRows = rowHeight;
            rowHeight = ImageList_Create(1, U(30), ILC_COLOR32, 1, 0);
            ListView_SetImageList(files, rowHeight, LVSIL_SMALL);
            ListView_SetImageList(results, rowHeight, LVSIL_SMALL);
            if (oldRows) ImageList_Destroy(oldRows);
        }

        void Column(HWND list, int index, const wchar_t* name, int width)
        {
            LVCOLUMNW col{};
            col.mask = LVCF_TEXT | LVCF_WIDTH; col.pszText = const_cast<wchar_t*>(name); col.cx = U(width);
            ListView_InsertColumn(list, index, &col);
        }

        void Create(HWND hwnd)
        {
            window = hwnd; dpi = GetDpiForWindow(window);
            title = Control(L"STATIC", L"RNGapp · 路网生成", SS_LEFT);
            subtitle = Control(L"STATIC", L"添加接收机 CSV，选择输出目录，一键生成完整路网与验证结果。", SS_LEFT);
            fileLabel = Control(L"STATIC", L"输入文件", SS_LEFT);
            countLabel = Control(L"STATIC", L"共 0 个文件", SS_RIGHT);
            add = Control(L"BUTTON", L"添加 CSV…", BS_PUSHBUTTON | WS_TABSTOP, Add);
            remove = Control(L"BUTTON", L"删除选中", BS_PUSHBUTTON | WS_TABSTOP, Remove);
            clear = Control(L"BUTTON", L"清空列表", BS_PUSHBUTTON | WS_TABSTOP, Clear);
            files = Control(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | WS_TABSTOP, FileList, WS_EX_CLIENTEDGE);
            ListView_SetExtendedListViewStyle(files, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
            Column(files, 0, L"文件名称", 330); Column(files, 1, L"完整路径", 610);
            outputLabel = Control(L"STATIC", L"结果输出目录", SS_LEFT);
            outputPath = Control(L"EDIT", L"", ES_AUTOHSCROLL | ES_READONLY | WS_TABSTOP, OutputPath, WS_EX_CLIENTEDGE);
            choose = Control(L"BUTTON", L"选择文件夹…", BS_PUSHBUTTON | WS_TABSTOP, ChooseOutput);
            start = Control(L"BUTTON", L"开始生成路网", BS_DEFPUSHBUTTON | WS_TABSTOP, Start);
            open = Control(L"BUTTON", L"打开输出文件夹", BS_PUSHBUTTON | WS_TABSTOP, OpenOutput);
            status = Control(L"STATIC", L"等待开始：请添加 CSV 文件并选择输出目录。", SS_LEFT, Status);
            progress = Control(PROGRESS_CLASSW, L"", PBS_SMOOTH, ProgressBar);
            SendMessageW(progress, PBM_SETRANGE32, 0, 100);
            logLabel = Control(L"STATIC", L"运行日志", SS_LEFT);
            log = Control(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP,
                Log, WS_EX_CLIENTEDGE);
            SendMessageW(log, EM_SETLIMITTEXT, 1000000, 0);
            resultsLabel = Control(L"STATIC", L"本次生成的文件", SS_LEFT);
            results = Control(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | WS_TABSTOP, ResultList, WS_EX_CLIENTEDGE);
            ListView_SetExtendedListViewStyle(results, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
            Column(results, 0, L"文件名称", 280); Column(results, 1, L"大小", 100);
            for (HWND button : {add, remove, clear, choose, start, open})
                SetWindowLongPtrW(button, GWL_STYLE, (GetWindowLongPtrW(button, GWL_STYLE) & ~BS_TYPEMASK) | BS_OWNERDRAW);
            for (HWND list : {files, results})
            {
                SetWindowTheme(list, L"Explorer", nullptr);
                ListView_SetBkColor(list, RGB(255,255,255));
                ListView_SetTextBkColor(list, RGB(255,255,255));
                ListView_SetTextColor(list, RGB(37,52,75));
            }
            SetWindowTheme(progress, L"", L"");
            SendMessageW(progress, PBM_SETBARCOLOR, 0, RGB(40,103,212));
            SendMessageW(progress, PBM_SETBKCOLOR, 0, RGB(222,230,240));
            RECT inset{U(12), U(8), U(380), U(150)};
            SendMessageW(log, EM_SETRECT, 0, reinterpret_cast<LPARAM>(&inset));
            Fonts(); Layout(); UpdateButtons();
            DragAcceptFiles(window, TRUE);
            SetTimer(window, RefreshTimer, 100, nullptr);
        }

        void Layout()
        {
            RECT rect{}; GetClientRect(window, &rect);
            const int width = MulDiv(rect.right, 96, static_cast<int>(dpi));
            const int height = MulDiv(rect.bottom, 96, static_cast<int>(dpi));
            const int margin = 24, body = width - 2 * margin;
            const auto vertical = MakeGuiVerticalLayout(height);
            auto place = [&](HWND control, int x, int y, int w, int h)
                { MoveWindow(control, U(x), U(y), U(std::max(1, w)), U(std::max(1, h)), TRUE); };
            place(title, margin, vertical.titleTop, body, 34);
            place(subtitle, margin, vertical.subtitleTop, body, 26);
            place(fileLabel, margin + 16, vertical.fileLabelTop, 150, 24);
            place(countLabel, margin + 166, vertical.fileLabelTop, 100, 24);
            place(add, width - margin - 368, vertical.buttonsTop, 128, 34);
            place(remove, width - margin - 228, vertical.buttonsTop, 100, 34);
            place(clear, width - margin - 116, vertical.buttonsTop, 100, 34);
            place(files, margin + 16, vertical.filesTop, body - 32, vertical.fileHeight);
            place(outputLabel, margin + 16, vertical.outputLabelTop, body - 32, 24);
            place(outputPath, margin + 16, vertical.outputTop, body - 330, 32);
            place(choose, width - margin - 302, vertical.outputTop, 134, 32);
            place(open, width - margin - 156, vertical.outputTop, 140, 32);
            place(start, margin, vertical.actionsTop, 180, vertical.actionHeight);
            place(status, margin, vertical.statusTop, body, 26);
            place(progress, margin, vertical.progressTop, body, 10);
            const int resultWidth = (body - 18) * 60 / 100;
            const int logWidth = body - resultWidth - 18;
            place(resultsLabel, margin + 16, vertical.bottomLabelTop, resultWidth - 32, 24);
            place(logLabel, margin + resultWidth + 34, vertical.bottomLabelTop, logWidth - 32, 24);
            place(results, margin + 16, vertical.bottomTop, resultWidth - 32, vertical.bottomHeight);
            place(log, margin + resultWidth + 34, vertical.bottomTop, logWidth - 32, vertical.bottomHeight);
            RECT inset{U(10), U(8), U(logWidth - 62), U(vertical.bottomHeight - 8)};
            SendMessageW(log, EM_SETRECT, 0, reinterpret_cast<LPARAM>(&inset));
            ListView_SetColumnWidth(files, 0, U((body - 32) * 45 / 100));
            ListView_SetColumnWidth(files, 1, U((body - 32) * 55 / 100 - 24));
            ListView_SetColumnWidth(results, 0, U(resultWidth - 148));
            ListView_SetColumnWidth(results, 1, U(86));
            InvalidateRect(window, nullptr, TRUE);
        }

        void Paint()
        {
            PAINTSTRUCT paint{}; HDC dc = BeginPaint(window, &paint);
            RECT rect{}; GetClientRect(window, &rect); FillRect(dc, &rect, backgroundBrush);
            const int w = MulDiv(rect.right, 96, static_cast<int>(dpi));
            const auto v = MakeGuiVerticalLayout(MulDiv(rect.bottom,96,static_cast<int>(dpi)));
            HPEN pen = CreatePen(PS_SOLID, 1, RGB(216,225,236));
            auto oldPen = SelectObject(dc, pen); auto oldBrush = SelectObject(dc, whiteBrush);
            auto card = [&](int x, int y, int width, int height)
                { RoundRect(dc,U(x),U(y),U(x+width),U(y+height),U(10),U(10)); };
            card(24,87,w-48,v.filesTop+v.fileHeight+16-87);
            card(24,v.outputLabelTop-12,w-48,v.outputTop+44-(v.outputLabelTop-12));
            const int resultWidth = (w-66)*60/100;
            card(24,v.bottomLabelTop-12,resultWidth,v.bottomTop+v.bottomHeight+14-(v.bottomLabelTop-12));
            card(24+resultWidth+18,v.bottomLabelTop-12,w-66-resultWidth,v.bottomTop+v.bottomHeight+14-(v.bottomLabelTop-12));
            SelectObject(dc,oldPen); SelectObject(dc,oldBrush); DeleteObject(pen); EndPaint(window,&paint);
        }

        LRESULT ColorControl(HDC dc, HWND control)
        {
            if (control == log)
            {
                SetTextColor(dc,RGB(228,237,250)); SetBkColor(dc,RGB(23,43,71));
                return reinterpret_cast<LRESULT>(logBrush);
            }
            SetBkMode(dc,TRANSPARENT);
            const bool muted = control == subtitle || control == countLabel || control == status;
            SetTextColor(dc,muted ? RGB(82,101,126) : RGB(37,52,75));
            if (control == title || control == subtitle || control == status)
                return reinterpret_cast<LRESULT>(backgroundBrush);
            return reinterpret_cast<LRESULT>(whiteBrush);
        }

        void DrawButton(const DRAWITEMSTRUCT& draw)
        {
            const bool primary = draw.hwndItem == start;
            const bool disabled = (draw.itemState & ODS_DISABLED) != 0;
            const bool pressed = (draw.itemState & ODS_SELECTED) != 0;
            COLORREF fill = primary ? (disabled ? RGB(151,171,202) : pressed ? RGB(32,88,186) : RGB(40,103,212))
                : disabled ? RGB(247,249,252) : pressed ? RGB(224,234,248) : RGB(255,255,255);
            HBRUSH brush = CreateSolidBrush(fill);
            HPEN pen = CreatePen(PS_SOLID,1,primary ? fill : RGB(207,217,230));
            auto oldBrush = SelectObject(draw.hDC,brush); auto oldPen = SelectObject(draw.hDC,pen);
            RoundRect(draw.hDC,draw.rcItem.left,draw.rcItem.top,draw.rcItem.right,draw.rcItem.bottom,U(6),U(6));
            SetBkMode(draw.hDC,TRANSPARENT);
            SetTextColor(draw.hDC, primary ? RGB(255,255,255) : disabled ? RGB(153,164,181) : RGB(37,52,75));
            auto oldFont=SelectObject(draw.hDC,primary ? sectionFont : font);
            wchar_t text[128]{}; GetWindowTextW(draw.hwndItem,text,128);
            RECT label=draw.rcItem; DrawTextW(draw.hDC,text,-1,&label,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            if ((draw.itemState & ODS_FOCUS) && !(draw.itemState & ODS_NOFOCUSRECT))
            { RECT focus=draw.rcItem; InflateRect(&focus,-U(4),-U(4)); DrawFocusRect(draw.hDC,&focus); }
            SelectObject(draw.hDC,oldFont); SelectObject(draw.hDC,oldPen); SelectObject(draw.hDC,oldBrush);
            DeleteObject(pen); DeleteObject(brush);
        }

        void AppendLog(const std::wstring& message)
        {
            if (message.empty()) return;
            if (GetWindowTextLengthW(log) > 800000) SetWindowTextW(log, L"（较早的日志已折叠）\r\n");
            std::wstring line = message;
            // The edit control needs CRLF, including for embedded error lines.
            std::wstring normalized;
            for (wchar_t ch : line) { if (ch == L'\n') normalized += L'\r'; if (ch != L'\r') normalized += ch; }
            normalized += L"\r\n";
            SendMessageW(log, EM_SETSEL, static_cast<WPARAM>(-1), static_cast<LPARAM>(-1));
            SendMessageW(log, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(normalized.c_str()));
            SendMessageW(log, EM_SCROLLCARET, 0, 0);
        }

        void UpdateButtons()
        {
            EnableWindow(add, !busy); EnableWindow(clear, !busy && !inputs.empty());
            EnableWindow(remove, !busy && ListView_GetSelectedCount(files) > 0);
            EnableWindow(choose, !busy); EnableWindow(files, !busy);
            EnableWindow(start, !busy && !inputs.empty() && !destination.empty());
            EnableWindow(open, !destination.empty());
            const auto count = L"共 " + std::to_wstring(inputs.size()) + L" 个文件";
            SetWindowTextW(countLabel, count.c_str());
        }

        void RebuildFiles()
        {
            ListView_DeleteAllItems(files);
            for (size_t i = 0; i < inputs.size(); ++i)
            {
                auto name = inputs[i].filename().wstring(), full = inputs[i].wstring();
                LVITEMW item{}; item.mask = LVIF_TEXT; item.iItem = static_cast<int>(i); item.pszText = name.data();
                ListView_InsertItem(files, &item);
                ListView_SetItemText(files, static_cast<int>(i), 1, full.data());
            }
            UpdateButtons();
        }

        void AddPaths(const std::vector<fs::path>& paths)
        {
            if (busy) { AppendLog(L"正在生成，请等待完成后再添加文件。"); return; }
            size_t added = 0;
            for (const auto& path : paths)
            {
                std::error_code error;
                auto full = fs::weakly_canonical(fs::absolute(path), error);
                auto ext = path.extension().wstring();
                std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t ch) { return std::towlower(ch); });
                if (error || ext != L".csv" || !fs::is_regular_file(full, error) || error)
                { AppendLog(L"未添加（请选择可读取的 CSV 文件）：" + path.wstring()); continue; }
                bool duplicate = false;
                for (const auto& existing : inputs)
                {
                    duplicate |= _wcsicmp(existing.c_str(), full.c_str()) == 0;
                    std::error_code equivalentError;
                    duplicate |= fs::equivalent(existing, full, equivalentError);
                }
                if (duplicate) { AppendLog(L"已在列表中：" + full.filename().wstring()); continue; }
                inputs.push_back(full); ++added;
            }
            RebuildFiles();
            if (added)
            {
                auto text = L"已添加 " + std::to_wstring(added) + L" 个文件；各文件将独立读取和预处理。";
                SetWindowTextW(status, text.c_str()); AppendLog(text);
            }
        }

        void Dialog(bool folder)
        {
            ComPtr<IFileOpenDialog> dialog;
            HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
            if (FAILED(hr)) { AppendLog(L"无法打开系统文件选择器。"); return; }
            DWORD options = 0; dialog->GetOptions(&options);
            dialog->SetOptions(options | FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST));
            dialog->SetTitle(folder ? L"选择路网结果输出文件夹" : L"选择接收机 CSV（可多选）");
            if (!folder)
            {
                const COMDLG_FILTERSPEC filter[] = {{L"接收机 CSV 文件", L"*.csv"}};
                dialog->SetFileTypes(1, filter);
            }
            else if (!destination.empty())
            {
                ComPtr<IShellItem> item;
                if (SUCCEEDED(SHCreateItemFromParsingName(destination.c_str(), nullptr, IID_PPV_ARGS(&item))))
                    dialog->SetFolder(item.Get());
            }
            hr = dialog->Show(window);
            if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return;
            if (FAILED(hr)) { AppendLog(L"文件选择失败。"); return; }
            ComPtr<IShellItemArray> selection;
            if (FAILED(dialog->GetResults(&selection))) return;
            DWORD count = 0; selection->GetCount(&count);
            std::vector<fs::path> selected;
            for (DWORD i = 0; i < count; ++i)
            {
                ComPtr<IShellItem> item; PWSTR value = nullptr;
                if (SUCCEEDED(selection->GetItemAt(i, &item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &value)))
                { selected.emplace_back(value); CoTaskMemFree(value); }
            }
            if (folder && !selected.empty())
            {
                destination = selected.front(); SetWindowTextW(outputPath, destination.c_str()); UpdateButtons();
                AppendLog(L"输出目录：" + destination.wstring());
            }
            else if (!folder) AddPaths(selected);
        }

        void StartJob()
        {
            if (busy || inputs.empty() || destination.empty()) return;
            busy = true; UpdateButtons();
            ListView_DeleteAllItems(results); SetWindowTextW(log, L"");
            SetWindowTextW(status, L"正在准备生成…"); SendMessageW(progress, PBM_SETPOS, 0, 0);
            AppendLog(L"输出目录：" + destination.wstring());
            AppendLog(L"同名结果将替换；其他文件保留。进度按处理阶段显示。");
            try
            {
                worker = std::thread([this, paths = inputs, output = destination]
                {
                    auto result = RunGeneration(paths, output, [this](const GenerationProgress& event)
                    {
                        std::lock_guard<std::mutex> lock(eventsMutex);
                        if (events.size() >= 4096) events.pop_front();
                        events.push_back(event);
                    });
                    std::lock_guard<std::mutex> lock(eventsMutex);
                    finished.emplace(std::move(result));
                });
            }
            catch (const std::exception& error)
            {
                busy = false; UpdateButtons(); SetWindowTextW(status, L"无法启动后台处理"); AppendLog(Wide(error.what()));
            }
        }

        void Refresh()
        {
            std::deque<GenerationProgress> pending;
            std::optional<GenerationResult> done;
            {
                std::lock_guard<std::mutex> lock(eventsMutex);
                pending.swap(events);
                if (finished) { done = std::move(finished); finished.reset(); }
            }
            // Batch append to avoid thousands of edit-control repaints per stage.
            std::wstring lines;
            for (const auto& event : pending) if (!event.message.empty()) lines += Wide(event.message) + L"\n";
            if (!lines.empty()) AppendLog(lines);
            if (!pending.empty())
            {
                const auto& event = pending.back();
                SetWindowTextW(status, Wide(event.stage).c_str()); SendMessageW(progress, PBM_SETPOS, event.percent, 0);
            }
            if (!done) return;
            if (worker.joinable()) worker.join();
            busy = false; UpdateButtons();
            if (done->succeeded)
            {
                for (size_t i = 0; i < done->files.size(); ++i)
                {
                    auto name = done->files[i].filename().wstring();
                    std::error_code error; auto bytes = fs::file_size(done->files[i], error);
                    auto size = error ? L"—" : std::to_wstring((bytes + 1023) / 1024) + L" KB";
                    LVITEMW item{}; item.mask = LVIF_TEXT; item.iItem = static_cast<int>(i); item.pszText = name.data();
                    ListView_InsertItem(results, &item); ListView_SetItemText(results, static_cast<int>(i), 1, size.data());
                }
                auto message = L"生成完成 · 已输出 " + std::to_wstring(done->files.size()) + L" 个文件";
                SetWindowTextW(status, message.c_str()); AppendLog(message);
            }
            else
            {
                SetWindowTextW(status, L"生成失败 · 请查看下方错误信息");
                MessageBoxW(window, Wide(done->error).c_str(), L"路网生成失败", MB_OK | MB_ICONERROR);
            }
        }

        void Command(int id)
        {
            if (busy && id != OpenOutput) return;
            switch (id)
            {
            case Add: Dialog(false); break;
            case Remove:
                for (int i = static_cast<int>(inputs.size()) - 1; i >= 0; --i)
                    if (ListView_GetItemState(files, i, LVIS_SELECTED) & LVIS_SELECTED) inputs.erase(inputs.begin() + i);
                RebuildFiles(); break;
            case Clear: inputs.clear(); RebuildFiles(); break;
            case ChooseOutput: Dialog(true); break;
            case Start: StartJob(); break;
            case OpenOutput:
                if (!destination.empty())
                {
                    const auto value = reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open", destination.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
                    if (value <= 32) AppendLog(L"无法打开输出文件夹，请检查目录是否存在：" + destination.wstring());
                }
                break;
            }
        }
    };

    LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE)
        {
            app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
        }
        if (!app) return DefWindowProcW(window, message, wParam, lParam);
        try
        {
            switch (message)
            {
            case WM_PAINT: app->Paint(); return 0;
            case WM_CTLCOLORSTATIC:
            case WM_CTLCOLOREDIT:
                return app->ColorControl(reinterpret_cast<HDC>(wParam),reinterpret_cast<HWND>(lParam));
            case WM_DRAWITEM:
                if (reinterpret_cast<DRAWITEMSTRUCT*>(lParam)->CtlType == ODT_BUTTON)
                { app->DrawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(lParam)); return TRUE; }
                break;
            case WM_CREATE: app->Create(window); return 0;
            case WM_SIZE: if (app->title) app->Layout(); return 0;
            case WM_GETMINMAXINFO:
            {
                auto info = reinterpret_cast<MINMAXINFO*>(lParam);
                MONITORINFO monitor{sizeof(monitor)};
                GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
                info->ptMinTrackSize = {std::min<int>(app->U(880), monitor.rcWork.right - monitor.rcWork.left),
                    std::min<int>(app->U(600), monitor.rcWork.bottom - monitor.rcWork.top)}; return 0;
            }
            case WM_DPICHANGED:
            {
                app->dpi = HIWORD(wParam); app->Fonts();
                auto rect = reinterpret_cast<RECT*>(lParam);
                SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left,
                    rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE); app->Layout(); return 0;
            }
            case WM_COMMAND: app->Command(LOWORD(wParam)); return 0;
            case WM_NOTIFY:
                if (reinterpret_cast<NMHDR*>(lParam)->code == LVN_GETEMPTYMARKUP)
                {
                    auto empty = reinterpret_cast<NMLVEMPTYMARKUP*>(lParam);
                    empty->dwFlags = EMF_CENTERED;
                    wcscpy_s(empty->szMarkup, empty->hdr.idFrom == FileList
                        ? L"将接收机 CSV 拖入窗口，或点击“添加 CSV”…"
                        : L"生成完成后，输出文件将显示在这里。");
                    return TRUE;
                }
                if (reinterpret_cast<NMHDR*>(lParam)->idFrom == FileList) app->UpdateButtons();
                return 0;
            case WM_DROPFILES:
            {
                const auto drop = reinterpret_cast<HDROP>(wParam);
                std::vector<fs::path> paths;
                const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
                for (UINT i = 0; i < count; ++i)
                {
                    std::wstring path(DragQueryFileW(drop, i, nullptr, 0) + 1, L'\0');
                    DragQueryFileW(drop, i, path.data(), static_cast<UINT>(path.size()));
                    path.resize(path.size() - 1); paths.emplace_back(path);
                }
                DragFinish(drop); app->AddPaths(paths); return 0;
            }
            case WM_TIMER: if (wParam == RefreshTimer) app->Refresh(); return 0;
            case WM_CLOSE:
                if (app->busy)
                { SetWindowTextW(app->status, L"正在生成，请等待处理结束后再关闭窗口。"); return 0; }
                DestroyWindow(window); return 0;
            case WM_DESTROY: KillTimer(window, RefreshTimer); DragAcceptFiles(window, FALSE); PostQuitMessage(0); return 0;
            }
        }
        catch (const std::exception& error)
        { MessageBoxW(window, Wide(error.what()).c_str(), L"操作失败", MB_OK | MB_ICONERROR); }
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show)
{
    // The command-line entry is useful for reproducible batch runs and regression testing.
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 1;
    std::vector<std::wstring> args(argv, argv + argc); LocalFree(argv);
    if (args.size() >= 2 && args[1] == L"--generate")
    {
        if (args.size() < 3) return 2;
        std::vector<fs::path> inputs;
        for (size_t i = 3; i < args.size(); ++i) inputs.emplace_back(args[i]);
        fs::path output(args[2]);
        auto result = RunGeneration(inputs, output);
        return result.succeeded ? 0 : 1;
    }
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(com)) { MessageBoxW(nullptr, L"无法初始化 Windows 文件选择器", L"启动失败", MB_OK | MB_ICONERROR); return 1; }
    INITCOMMONCONTROLSEX common{sizeof(common), ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&common);
    int code = 1;
    try
    {
        App app;
        WNDCLASSEXW cls{}; cls.cbSize = sizeof(cls); cls.hInstance = instance; cls.lpfnWndProc = WindowProc;
        cls.lpszClassName = L"RNGapp.MainWindow"; cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.hIcon = LoadIconW(nullptr, IDI_APPLICATION); cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        RegisterClassExW(&cls);
        const UINT dpi = GetDpiForSystem();
        POINT pointer{}; GetCursorPos(&pointer);
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromPoint(pointer, MONITOR_DEFAULTTOPRIMARY), &monitor);
        const int width = std::min<int>(MulDiv(1080, dpi, 96), monitor.rcWork.right - monitor.rcWork.left);
        const int height = std::min<int>(MulDiv(940, dpi, 96), monitor.rcWork.bottom - monitor.rcWork.top);
        HWND window = CreateWindowExW(0, cls.lpszClassName, L"路网生成工具 · RNGapp", WS_OVERLAPPEDWINDOW,
            monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - width) / 2,
            monitor.rcWork.top + (monitor.rcWork.bottom - monitor.rcWork.top - height) / 2,
            width, height, nullptr, nullptr, instance, &app);
        if (window)
        {
            ShowWindow(window, show); UpdateWindow(window);
            MSG message{};
            while (GetMessageW(&message, nullptr, 0, 0) > 0)
            {
                if (!IsDialogMessageW(window, &message)) { TranslateMessage(&message); DispatchMessageW(&message); }
            }
            code = static_cast<int>(message.wParam);
        }
    }
    catch (const std::exception& error) { MessageBoxW(nullptr, Wide(error.what()).c_str(), L"启动失败", MB_OK | MB_ICONERROR); }
    CoUninitialize(); return code;
}
