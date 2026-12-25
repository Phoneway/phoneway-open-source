#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "archive_engine.h"
#include "ofp_image.h"
#include "phoneway_style.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <atomic>
#include <commctrl.h>
#include <commdlg.h>
#include <cwctype>
#include <iomanip>
#include <limits>
#include <memory>
#include <shellapi.h>
#include <shlobj.h>
#include <sstream>
#include <thread>
#include <unordered_map>

namespace {
using namespace unpacker;
constexpr UINT complete=WM_APP+1,progressMessage=WM_APP+2,entryMessage=WM_APP+3;
enum {
  Browse = 101,
  Destination,
  Preview,
  Selected,
  All,
  Cancel,
  ArchiveList,
  Password,
  SourcePath,
  DestinationPath,
  StatusText,
  PreviewText,
  Search,
  Preserve,
  Limit,
  FormatHelp,
  Meter,
  FormatTree,
  PauseOperation,
  VerifyIntegrity,
  CheckVisible=200, ClearChecks, ShowFolders, ClearLog, OperationLog, ProgressText,
  ChoiceSummary, Theme, LogLabel, SourceLabel, DestinationLabel, SearchLabel, Reload, SourceHash
};
struct Completion {
  std::wstring text;
  std::vector<Entry> entries;
  std::wstring preview;
  bool listing = false;
  bool previewing = false;
  bool extraction = false, verification=false, success = false;
  bool ofpZip=false;
  uint64_t processed=0;
};
struct App {
  bool partitionTable=false;
  HWND window{}, source{}, destination{}, password{}, listbox{}, status{},
      preview{}, browse{}, choose{}, previewButton{}, selected{}, all{},
      cancel{}, search{}, preserve{}, limit{}, limitLabel{}, meter{},
      formatHelp{}, tree{}, pause{}, verifyButton{}, checkVisible{}, clearChecks{},
      showFolders{}, clearLog{}, log{}, progressText{}, choiceSummary{}, theme{},
      logLabel{}, sourceLabel{}, destinationLabel{}, searchLabel{}, reload{}, sourceHash{};
  bool hashing=false;
  std::vector<bool> checked;
  bool rebuilding=false, foldersVisible=false, dark=true;
  uint64_t lastLogged=0;
  std::chrono::steady_clock::time_point logTime{};
  int tableWidth=0;
  UINT dpi=96;
  std::vector<Entry> entries;
  std::vector<size_t> visible;
  std::wstring folderFilter, logBuffer;
  uint64_t progressTotal = 0;
  bool totalKnown = false;
  std::filesystem::path sourcePath, destinationPath;
  std::thread worker;
  OperationControl operationControl;
  bool verifying = false;
  bool busy = false;
  HFONT font{}, headingFont{}, previewFont{};
  HBRUSH headerBrush = CreateSolidBrush(RGB(19, 41, 58));
  HBRUSH darkBackground=CreateSolidBrush(RGB(21,31,37));
  HBRUSH darkInput=CreateSolidBrush(RGB(29,43,49));
  HWND brand{}, heading{}, passLabel{}, archiveLabel{}, previewLabel{};
  ~App() {
    if (worker.joinable())
      worker.join();
    if (font)
      DeleteObject(font);
    if (headingFont)
      DeleteObject(headingFont);
    if (previewFont)
      DeleteObject(previewFont);
    if (headerBrush) DeleteObject(headerBrush);
    if(darkBackground)DeleteObject(darkBackground);
    if(darkInput)DeleteObject(darkInput);
  }
};

std::wstring text(HWND window) {
  std::wstring result(static_cast<size_t>(GetWindowTextLengthW(window)) + 1,
                      L'\0');
  GetWindowTextW(window, result.data(), static_cast<int>(result.size()));
  result.resize(wcslen(result.c_str()));
  return result;
}
std::string utf8(std::wstring value) {
  if (value.empty())
    return {};
  int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                                  static_cast<int>(value.size()), nullptr, 0,
                                  nullptr, nullptr);
  if (!count)
    return {};
  std::string result(count, '\0');
  WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                      static_cast<int>(value.size()), result.data(), count,
                      nullptr, nullptr);
  SecureZeroMemory(value.data(), value.size() * sizeof(wchar_t));
  return result;
}
std::wstring displayError(const char *message) {
  int count = MultiByteToWideChar(CP_UTF8, 0, message, -1, nullptr, 0);
  if (!count)
    return L"Archive operation failed.";
  std::wstring result(count, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, message, -1, result.data(), count);
  result.resize(count - 1);
  return result;
}
std::wstring previewText(const std::vector<unsigned char> &data) {
  if (data.empty())
    return L"Empty file.";
  std::wostringstream out;
  out << L"First " << data.size() << L" bytes (hexadecimal and ASCII)\r\n\r\n";
  for (size_t row = 0; row < data.size(); row += 8) {
    out << std::hex << std::setw(6) << std::setfill(L'0') << row << L"  ";
    for (size_t column = 0; column < 8; ++column) {
      if (row + column < data.size())
        out << std::setw(2) << static_cast<unsigned>(data[row + column])
            << L' ';
      else
        out << L"   ";
    }
    out << L"  ";
    for (size_t column = 0; column < 8 && row + column < data.size();
         ++column) {
      auto byte = data[row + column];
      out << (byte >= 32 && byte < 127 ? static_cast<wchar_t>(byte) : L'.');
    }
    out << L"\r\n";
  }
  return out.str();
}
HWND create(App *app, const wchar_t *cls, const wchar_t *label, DWORD style,
            int id = 0, DWORD ex = 0) {
  style = phoneway_ui::styledButton(cls, style);
  HWND hwnd = CreateWindowExW(ex, cls, label, WS_CHILD | WS_VISIBLE | style, 0,
                              0, 0, 0, app->window,
                              reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                              GetModuleHandleW(nullptr), nullptr);
  SendMessageW(hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(app->font), TRUE);
  return hwnd;
}
constexpr std::array<const wchar_t*,5> columnNames{L"Label",L"File name / path",L"Source offset",L"Length",L"Type"};
std::wstring sizeLabel(int64_t bytes){
  if(bytes<0)return L"Unknown";
  std::wostringstream result;
  if(bytes>=1024ll*1024*1024)result<<std::fixed<<std::setprecision(2)<<static_cast<double>(bytes)/(1024*1024*1024)<<L" GiB";
  else if(bytes>=1024*1024)result<<std::fixed<<std::setprecision(2)<<static_cast<double>(bytes)/(1024*1024)<<L" MiB";
  else if(bytes>=1024)result<<std::fixed<<std::setprecision(1)<<static_cast<double>(bytes)/1024<<L" KiB";
  else result<<bytes<<L" B";
  return result.str();
}
std::wstring offsetLabel(const Entry& entry){
  if(!entry.sourceOffset)return L"—";
  std::wostringstream out;out<<L"0x"<<std::uppercase<<std::hex<<std::setfill(L'0')<<std::setw(8)<<*entry.sourceOffset;
  return out.str();
}
std::array<std::wstring,5> cells(const Entry& entry,bool partitions){
  auto path=entry.name;while(!path.empty()&&(path.back()==L'/'||path.back()==L'\\'))path.pop_back();
  auto slash=path.find_last_of(L"/\\");auto label=slash==std::wstring::npos?path:path.substr(slash+1);
  std::wstring type=entry.directory?L"Folder":entry.partition?L"Partition":entry.regular?L"File":L"Special";
  if(entry.encrypted)type+=L" / Locked";
  if(!entry.label.empty())label=entry.label;
  if(partitions)return {label,entry.name,entry.startAddress.empty()?L"-":entry.startAddress,sizeLabel(entry.size),offsetLabel(entry)};
  return {label,entry.name,offsetLabel(entry),sizeLabel(entry.size),type};
}
bool eligible(App* app,const Entry& entry){
  return entry.regular||(entry.directory&&SendMessageW(app->preserve,BM_GETCHECK,0,0)==BST_CHECKED);
}
void appendLog(App* app,const std::wstring& message){
  if(!app->log)return;
  SYSTEMTIME now{};GetLocalTime(&now);wchar_t clock[24]{};
  swprintf_s(clock,L"[%02u:%02u:%02u] ",now.wHour,now.wMinute,now.wSecond);
  auto line=std::wstring(clock)+message+L"\r\n";
  app->logBuffer+=line;
  if(app->logBuffer.size()>60000){
    size_t cut=app->logBuffer.find(L'\n',app->logBuffer.size()/2);
    if(cut==std::wstring::npos)app->logBuffer.clear();else app->logBuffer.erase(0,cut+1);
  }
  if(app->logBuffer.size()>60000){
    SetWindowTextW(app->log,app->logBuffer.c_str());
  } else {
    const int end=GetWindowTextLengthW(app->log);
    SendMessageW(app->log,EM_SETSEL,static_cast<WPARAM>(end),static_cast<LPARAM>(end));
    SendMessageW(app->log,EM_REPLACESEL,FALSE,reinterpret_cast<LPARAM>(line.c_str()));
  }
  SendMessageW(app->log,EM_SCROLLCARET,0,0);
  SendMessageW(app->log,WM_VSCROLL,SB_BOTTOM,0);
}
void report(App* app,const std::wstring& message,bool log=true){
  SetWindowTextW(app->status,message.c_str());
  if(log)appendLog(app,message);
}
void updateChoice(App* app){
  size_t checks=0,allowed=0;
  for(size_t i=0;i<app->entries.size();++i)if(eligible(app,app->entries[i])){
    ++allowed;if(i<app->checked.size()&&app->checked[i])++checks;
  }
  if(app->choiceSummary)SetWindowTextW(app->choiceSummary,(std::to_wstring(checks)+L" checked / "+std::to_wstring(allowed)+L" extractable").c_str());
  EnableWindow(app->selected,!app->busy&&checks>0);
  EnableWindow(app->all,!app->busy&&allowed>0);
  EnableWindow(app->verifyButton,!app->busy&&allowed>0);
  EnableWindow(app->previewButton,!app->busy&&std::any_of(app->entries.begin(),app->entries.end(),[](const auto& item){return item.regular;}));
  EnableWindow(app->checkVisible,!app->busy&&!app->visible.empty());
  EnableWindow(app->clearChecks,!app->busy&&checks>0);
}
void setBusy(App *app, bool busy) {
  app->busy = busy;
  for (HWND item : {app->browse, app->choose, app->listbox, app->password, app->search,
                    app->preserve, app->limit, app->tree, app->showFolders, app->checkVisible, app->clearChecks})
    EnableWindow(item, !busy);
  EnableWindow(app->sourceHash, !busy && !app->sourcePath.empty());
  EnableWindow(app->reload, !busy && !app->sourcePath.empty());
  EnableWindow(app->cancel, busy);
  EnableWindow(app->pause, FALSE);
  SetWindowTextW(app->pause, L"Pause");
  updateChoice(app);
}
std::wstring lower(std::wstring value) {
  std::transform(value.begin(), value.end(), value.begin(), towlower);
  return value;
}
void refreshEntries(App *app) {
  if (!app->listbox)return;
  auto query=lower(text(app->search));
  app->rebuilding=true;
  SendMessageW(app->listbox,WM_SETREDRAW,FALSE,0);
  ListView_DeleteAllItems(app->listbox);
  app->visible.clear();
  for(size_t i=0;i<app->entries.size();++i){
    const auto& entry=app->entries[i];
    auto normalized=entry.name;std::replace(normalized.begin(),normalized.end(),L'\\',L'/');
    if(!app->folderFilter.empty()&&!normalized.starts_with(app->folderFilter))continue;
    if(!query.empty()&&lower(entry.name).find(query)==std::wstring::npos&&lower(entry.label).find(query)==std::wstring::npos&&lower(entry.startAddress).find(query)==std::wstring::npos)continue;
    auto row=static_cast<int>(app->visible.size());app->visible.push_back(i);
    auto fields=cells(entry,app->partitionTable);LVITEMW item{};item.mask=LVIF_TEXT;item.iItem=row;item.pszText=fields[0].data();
    ListView_InsertItem(app->listbox,&item);
    for(int col=1;col<static_cast<int>(fields.size());++col)ListView_SetItemText(app->listbox,row,col,fields[col].data());
    ListView_SetCheckState(app->listbox,row,i<app->checked.size()&&app->checked[i]&&eligible(app,entry));
  }
  SendMessageW(app->listbox,WM_SETREDRAW,TRUE,0);
  app->rebuilding=false;InvalidateRect(app->listbox,nullptr,FALSE);updateChoice(app);
}
void checkVisible(App* app,bool value){
  if(!value)std::fill(app->checked.begin(),app->checked.end(),false);
  else for(auto index:app->visible)if(eligible(app,app->entries[index]))app->checked[index]=true;
  refreshEntries(app);
}
void rebuildTree(App *app) {
  SendMessageW(app->tree, TVM_DELETEITEM, 0,
               reinterpret_cast<LPARAM>(TVI_ROOT));
  app->folderFilter.clear();
  TVINSERTSTRUCTW item{};
  item.hParent = TVI_ROOT;
  item.hInsertAfter = TVI_LAST;
  item.item.mask = TVIF_TEXT;
  item.item.pszText = const_cast<wchar_t *>(L"All archive contents");
  auto root = reinterpret_cast<HTREEITEM>(SendMessageW(
      app->tree, TVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&item)));
  std::unordered_map<std::wstring, HTREEITEM> folders{{L"", root}};
  for (const auto &entry : app->entries) {
    std::wstring path = entry.name;
    std::replace(path.begin(), path.end(), L'\\', L'/');
    size_t start = 0;
    HTREEITEM parent = root;
    while (true) {
      auto end = path.find(L'/', start);
      if (end == path.npos)
        break;
      if (end == start) {
        start = end + 1;
        continue;
      }
      auto prefix = path.substr(0, end + 1);
      auto existing = folders.find(prefix);
      if (existing == folders.end()) {
        auto name = path.substr(start, end - start);
        item = {};
        item.hParent = parent;
        item.hInsertAfter = TVI_LAST;
        item.item.mask = TVIF_TEXT;
        item.item.pszText = name.data();
        auto node = reinterpret_cast<HTREEITEM>(SendMessageW(
            app->tree, TVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&item)));
        folders.emplace(prefix, node);
        parent = node;
      } else
        parent = existing->second;
      start = end + 1;
    }
  }
  SendMessageW(app->tree, TVM_EXPAND, TVE_EXPAND,
               reinterpret_cast<LPARAM>(root));
  SendMessageW(app->tree, TVM_SELECTITEM, TVGN_CARET,
               reinterpret_cast<LPARAM>(root));
  refreshEntries(app);
}
std::wstring selectedFolder(App *app, HTREEITEM node) {
  std::wstring path;
  while (node) {
    auto parent = reinterpret_cast<HTREEITEM>(
        SendMessageW(app->tree, TVM_GETNEXTITEM, TVGN_PARENT,
                     reinterpret_cast<LPARAM>(node)));
    if (!parent)
      break;
    wchar_t name[1024]{};
    TVITEMW item{};
    item.mask = TVIF_TEXT;
    item.hItem = node;
    item.pszText = name;
    item.cchTextMax = 1024;
    SendMessageW(app->tree, TVM_GETITEMW, 0, reinterpret_cast<LPARAM>(&item));
    path = std::wstring(name) + L"/" + path;
    node = parent;
  }
  return path;
}
void launch(App *app, int operation, std::vector<size_t> selected = {}) {
  if (app->busy || app->sourcePath.empty())
    return;
  if ((operation == 1 || operation == 2) && selected.empty()) {
    report(app,L"Select a file or check extractable entries first.");
    return;
  }
  if (operation == 2 && app->destinationPath.empty()) {
    report(app,L"Choose a destination folder.");
    return;
  }
  ExtractOptions options;
  options.preserveFolders =
      SendMessageW(app->preserve, BM_GETCHECK, 0, 0) == BST_CHECKED;
  if (operation == 2 || operation == 3) {
    try {
      size_t used = 0;
      auto value = text(app->limit);
      auto gib = std::stoull(value, &used);
      if (!gib || used != value.size() || gib > 16384)
        throw std::runtime_error("Invalid output limit");
      options.maximumOutput = gib * 1024ull * 1024 * 1024;
    } catch (...) {
      report(app,L"Enter an output limit from 1 to 16,384 GiB.");
      return;
    }
  }
  app->progressTotal = 0;
  app->totalKnown = operation >= 2;
  app->verifying = operation == 3;
  app->hashing = operation == 4;
  if (app->hashing) {
    std::error_code error;
    app->progressTotal = std::filesystem::file_size(app->sourcePath,error);
    app->totalKnown = !error;
    SetWindowTextW(app->preview,L"");
  }
  SendMessageW(app->meter, PBM_SETPOS, 0, 0);
  auto measure=[&](size_t index) {
      const auto &item = app->entries.at(index);
      if (item.size < 0 ||
          static_cast<uint64_t>(item.size) > UINT64_MAX - app->progressTotal)
        app->totalKnown = false;
      else
        app->progressTotal += static_cast<uint64_t>(item.size);
  };
  if(operation==2)for(auto index:selected)measure(index);
  if(operation==3)for(size_t i=0;i<app->entries.size();++i)if(app->entries[i].regular)measure(i);
  app->lastLogged=0;app->logTime=std::chrono::steady_clock::now();
  if(app->progressText)SetWindowTextW(app->progressText,L"0 B processed");
  if (app->worker.joinable())
    app->worker.join();
  app->operationControl.reset();
  setBusy(app, true);
  EnableWindow(app->cancel, TRUE);
  EnableWindow(app->pause, operation >= 2);
  report(app, operation == 0   ? L"Reading archive…"
                              : operation == 1 ? L"Reading file preview…"
                              : operation == 4 ? L"Hashing source file..."
                              : operation == 3 ? L"Verifying archive…"
                                               : L"Extracting files…");
  if(operation==0)appendLog(app,L"Source: "+app->sourcePath.filename().wstring());
  if(operation==2)appendLog(app,std::to_wstring(selected.size())+L" selected entries. "+(app->totalKnown?sizeLabel(static_cast<int64_t>(app->progressTotal))+L" expected output.":L"Output size unavailable; byte progress will be shown."));
  auto password = app->hashing ? std::string{} : utf8(text(app->password));
  if (operation == 0) {
    app->entries.clear();
    app->visible.clear();
    app->checked.clear();
    app->folderFilter.clear();
    SendMessageW(app->tree, TVM_DELETEITEM, 0,
                 reinterpret_cast<LPARAM>(TVI_ROOT));
    ListView_DeleteAllItems(app->listbox);
    SetWindowTextW(app->preview, L"");
  }
  app->worker = std::thread([app, operation, options,
                             selected = std::move(selected),
                             password = std::move(password)]() mutable {
    auto result = std::make_unique<Completion>();
    result->listing = operation == 0;
    result->previewing = operation == 1;
    result->extraction = operation == 2;
    result->verification=operation==3;
    try {
      if (operation == 0) {
        result->ofpZip=isZipWrappedOfp(app->sourcePath);
        if(isOps(app->sourcePath)||(isOfp(app->sourcePath)&&!result->ofpZip)){
          const auto layout=inspectOfpLayout(app->sourcePath);
          result->preview=layout.format+(layout.packageId.empty()?L"":L"   |   "+layout.packageId)+
              (layout.pageSize?L"\r\nSector size: "+std::to_wstring(layout.pageSize)+L" bytes":L"")+
              L"\r\nManifest offset: "+std::to_wstring(layout.manifestOffset)+L"\r\nManifest length: "+
              std::to_wstring(layout.manifestLength)+L" bytes\r\n\r\n";
        }
        result->entries = list(app->sourcePath, password, [&](uint64_t) {
          return app->operationControl.proceed();
        });
        if(!result->preview.empty())result->preview+=std::to_wstring(result->entries.size())+
            L" manifest entries\r\nStartAddr is the declared device address. A dash means unavailable. Source offset is measured in file bytes.";
        result->text =
            std::to_wstring(result->entries.size()) + L" entries listed.";
      } else if (operation == 1) {
        result->preview = previewText(
            unpacker::preview(app->sourcePath, selected.front(), password, [&](uint64_t) {
              return app->operationControl.proceed();
            }));
        result->text = L"Preview loaded.";
      } else if (operation == 4) {
        auto digest = sourceSha256(app->sourcePath,[&](uint64_t done) {
          result->processed=done;
          PostMessageW(app->window,progressMessage,static_cast<WPARAM>(done),0);
          return app->operationControl.proceed();
        });
        result->previewing=true;
        result->preview=L"SOURCE SHA-256\r\n"+digest+L"\r\n\r\n"+std::to_wstring(result->processed)+L" bytes read";
        result->text=L"Source SHA-256 calculated.";
      } else if (operation == 3) {
        uint64_t last = 0;
        size_t count = verifyIntegrity(
            app->sourcePath, password,
            [&](uint64_t bytes) {
              result->processed=bytes;
              if (bytes == 0 || bytes - last >= 65536) {
                PostMessageW(app->window, progressMessage,
                             static_cast<WPARAM>(bytes), 0);
                last = bytes;
              }
              return app->operationControl.proceed();
            },
            options.maximumOutput);
        result->text =
            std::to_wstring(count) + (count == 1 ? L" file verified successfully." : L" files verified successfully.");
        result->previewing = true;
        result->preview = L"INTEGRITY REPORT\r\n\r\n" + result->text +
                          L"\r\nDecoded contents and available archive "
                          L"checksums validated. No destination files written.";
      } else {
        uint64_t last = 0;size_t logged=0;
        options.entryComplete=[&](std::wstring_view name,bool directory){
          if(logged++>=16)return;
          try{
            auto message=std::make_unique<std::wstring>((directory?L"Folder ready: ":L"Extracted: ")+std::wstring(name));
            if(PostMessageW(app->window,entryMessage,0,reinterpret_cast<LPARAM>(message.get())))message.release();
          }catch(...){/* Optional output reporting must not interrupt verified extraction. */}
        };
        auto count = extract(
            app->sourcePath, app->destinationPath, selected, password,
            [&](uint64_t bytes) {
              result->processed=bytes;
              if (bytes == 0 || bytes - last >= 65536) {
                PostMessageW(app->window, progressMessage,
                             static_cast<WPARAM>(bytes), 0);
                last = bytes;
              }
              return app->operationControl.proceed();
            },
            options);
        const bool directories =
            std::any_of(selected.begin(), selected.end(), [&](size_t index) {
              return app->entries.at(index).directory;
            });
        result->text = std::to_wstring(count) +
                       (directories ? (count==1?L" entry extracted successfully.":L" entries extracted successfully.") : (count==1?L" file extracted successfully.":L" files extracted successfully."));
      }
      result->success = true;
    } catch (const std::exception &error) {
      result->text = displayError(error.what());
    }
    if (!password.empty())
      SecureZeroMemory(password.data(), password.size());
    if (PostMessageW(app->window, complete, 0,
                     reinterpret_cast<LPARAM>(result.get())))
      result.release();
  });
}
void sourceSelected(App *app, const std::filesystem::path &path) {
  SetWindowTextW(app->search,L"");
  app->sourcePath = path;
  SetWindowTextW(app->source, path.c_str());
  launch(app, 0);
}
void browseSource(App *app) {
  wchar_t path[32768]{};
  OPENFILENAMEW dialog{sizeof(dialog)};
  dialog.hwndOwner = app->window;
  dialog.lpstrFile = path;
  dialog.nMaxFile = 32768;
  dialog.lpstrFilter = L"Archives and firmware "
                       L"images\0*.ofp;*.ops;*.zip;*.rar;*.7z;*.gz;*.gzip;*.tar;*.tgz;*."
                       L"bz2;*.xz;*.zst;*.zstd;*.img;*.bin\0All files\0*.*\0";
  dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  if (GetOpenFileNameW(&dialog))
    sourceSelected(app, path);
}
void chooseDestination(App *app) {
  IFileDialog *dialog = nullptr;
  if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr,
                                 CLSCTX_INPROC_SERVER,
                                 IID_PPV_ARGS(&dialog)))) {
    DWORD flags = 0;
    dialog->GetOptions(&flags);
    dialog->SetOptions(flags | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM |
                       FOS_PATHMUSTEXIST);
    if (SUCCEEDED(dialog->Show(app->window))) {
      IShellItem *item = nullptr;
      if (SUCCEEDED(dialog->GetResult(&item))) {
        PWSTR path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
          app->destinationPath = path;
          SetWindowTextW(app->destination, path);
          CoTaskMemFree(path);
        }
        item->Release();
      }
    }
    dialog->Release();
  }
}
std::vector<size_t> selections(App *app, bool all) {
  std::vector<size_t> result;
  for(size_t i=0;i<app->entries.size();++i)if(eligible(app,app->entries[i])&&(all||(i<app->checked.size()&&app->checked[i])))
    result.push_back(app->entries[i].index);
  return result;
}
std::vector<size_t> previewSelection(App* app){
  auto row=ListView_GetNextItem(app->listbox,-1,LVNI_SELECTED);
  if(row>=0&&static_cast<size_t>(row)<app->visible.size()){
    const auto& item=app->entries[app->visible[row]];
    if(item.regular)return {item.index};
    return {};
  }
  for(auto index:app->visible)if(app->entries[index].regular&&app->checked[index])return {app->entries[index].index};
  return {};
}
COLORREF panelColor(App* app){return app->dark?RGB(29,43,49):RGB(255,255,255);}
COLORREF inkColor(App* app){return app->dark?RGB(238,245,241):RGB(28,48,45);}
void applyColors(App* app){
  ListView_SetBkColor(app->listbox,panelColor(app));
  ListView_SetTextBkColor(app->listbox,panelColor(app));
  ListView_SetTextColor(app->listbox,inkColor(app));
  TreeView_SetBkColor(app->tree,panelColor(app));TreeView_SetTextColor(app->tree,inkColor(app));
  SendMessageW(app->meter,PBM_SETBARCOLOR,0,RGB(32,169,115));
  InvalidateRect(ListView_GetHeader(app->listbox),nullptr,FALSE);
  RedrawWindow(app->window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
}
LRESULT CALLBACK headerProc(HWND window,UINT message,WPARAM wparam,LPARAM lparam,UINT_PTR id,DWORD_PTR context){
  auto app=reinterpret_cast<App*>(context);
  if(message==WM_PAINT||message==WM_PRINTCLIENT){
    PAINTSTRUCT ps{};HDC dc=message==WM_PAINT?BeginPaint(window,&ps):reinterpret_cast<HDC>(wparam);
    RECT area{};GetClientRect(window,&area);HBRUSH brush=CreateSolidBrush(app->dark?RGB(40,59,64):RGB(227,237,234));
    FillRect(dc,&area,brush);DeleteObject(brush);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,inkColor(app));
    auto font=SelectObject(dc,app->font);
    for(int i=0;i<Header_GetItemCount(window)&&i<static_cast<int>(columnNames.size());++i){
      RECT rect{};Header_GetItemRect(window,i,&rect);rect.left+=MulDiv(8,app->dpi,96);rect.right-=MulDiv(4,app->dpi,96);
      wchar_t title[64]{};
      HDITEMW info{};info.mask=HDI_TEXT;info.pszText=title;info.cchTextMax=64;
      Header_GetItem(window,i,&info);
      DrawTextW(dc,title,-1,&rect,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
      HPEN line=CreatePen(PS_SOLID,1,app->dark?RGB(78,99,102):RGB(173,194,187));auto old=SelectObject(dc,line);
      MoveToEx(dc,rect.right+3,rect.top,nullptr);LineTo(dc,rect.right+3,rect.bottom);SelectObject(dc,old);DeleteObject(line);
    }
    SelectObject(dc,font);if(message==WM_PAINT)EndPaint(window,&ps);return 0;
  }
  if(message==WM_ERASEBKGND)return 1;
  if(message==WM_NCDESTROY)RemoveWindowSubclass(window,headerProc,id);
  return DefSubclassProc(window,message,wparam,lparam);
}
LRESULT CALLBACK preserveProc(HWND window,UINT message,WPARAM wparam,LPARAM lparam,UINT_PTR id,DWORD_PTR data){
  auto app=reinterpret_cast<App*>(data);
  if(message==WM_ERASEBKGND)return 1;
  if(message==WM_PAINT||message==WM_PRINTCLIENT){
    PAINTSTRUCT ps{};HDC dc=message==WM_PAINT?BeginPaint(window,&ps):reinterpret_cast<HDC>(wparam);
    RECT bounds{};GetClientRect(window,&bounds);
    FillRect(dc,&bounds,app->dark?app->darkBackground:GetSysColorBrush(COLOR_WINDOW));
    int size=MulDiv(16,app->dpi,96),y=(bounds.bottom-size)/2;
    bool checked=SendMessageW(window,BM_GETCHECK,0,0)==BST_CHECKED;
    HBRUSH brush=CreateSolidBrush(checked?RGB(29,149,100):panelColor(app));
    HPEN border=CreatePen(PS_SOLID,1,RGB(106,141,137));auto oldBrush=SelectObject(dc,brush),oldPen=SelectObject(dc,border);
    RoundRect(dc,1,y,1+size,y+size,4,4);SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(brush);DeleteObject(border);
    if(checked){
      HPEN tick=CreatePen(PS_SOLID,MulDiv(2,app->dpi,96),RGB(255,255,255));auto old=SelectObject(dc,tick);
      MoveToEx(dc,size/4,y+size/2,nullptr);LineTo(dc,size/2,y+3*size/4);LineTo(dc,7*size/8,y+size/4);SelectObject(dc,old);DeleteObject(tick);
    }
    auto font=SelectObject(dc,app->font);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,inkColor(app));
    bounds.left=MulDiv(22,app->dpi,96);DrawTextW(dc,L"Preserve folders",-1,&bounds,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);SelectObject(dc,font);
    if(GetFocus()==window)DrawFocusRect(dc,&bounds);
    if(message==WM_PAINT)EndPaint(window,&ps);return 0;
  }
  if(message==WM_NCDESTROY)RemoveWindowSubclass(window,preserveProc,id);
  auto result=DefSubclassProc(window,message,wparam,lparam);
  if(message==WM_LBUTTONUP||message==WM_KEYUP||message==BM_SETCHECK||message==WM_SETFOCUS||message==WM_KILLFOCUS)InvalidateRect(window,nullptr,FALSE);
  return result;
}
LRESULT CALLBACK meterProc(HWND window,UINT message,WPARAM wparam,LPARAM lparam,UINT_PTR id,DWORD_PTR data){
  auto app=reinterpret_cast<App*>(data);
  if(message==WM_ERASEBKGND)return 1;
  if(message==WM_PAINT||message==WM_PRINTCLIENT){
    PAINTSTRUCT paint{};HDC dc=message==WM_PAINT?BeginPaint(window,&paint):reinterpret_cast<HDC>(wparam);
    RECT rect{};GetClientRect(window,&rect);
    HBRUSH track=CreateSolidBrush(app->dark?RGB(48,68,73):RGB(220,231,226));FillRect(dc,&rect,track);DeleteObject(track);
    auto position=std::clamp<LRESULT>(SendMessageW(window,PBM_GETPOS,0,0),0,1000);
    rect.right=rect.left+static_cast<LONG>((rect.right-rect.left)*position/1000);
    HBRUSH fill=CreateSolidBrush(RGB(37,168,108));FillRect(dc,&rect,fill);DeleteObject(fill);
    if(message==WM_PAINT)EndPaint(window,&paint);return 0;
  }
  if(message==WM_NCDESTROY)RemoveWindowSubclass(window,meterProc,id);
  auto result=DefSubclassProc(window,message,wparam,lparam);
  if(message==PBM_SETPOS||message==PBM_SETRANGE32)InvalidateRect(window,nullptr,FALSE);
  return result;
}
void updateFonts(App* app,UINT dpi){
  auto oldFont=app->font,oldTitle=app->headingFont,oldPreview=app->previewFont;
  app->dpi=dpi;
  app->font=CreateFontW(-MulDiv(16,dpi,96),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
  app->headingFont=CreateFontW(-MulDiv(27,dpi,96),0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
  app->previewFont=CreateFontW(-MulDiv(13,dpi,96),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Consolas");
  for(HWND child=GetWindow(app->window,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))
    SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(child==app->heading?app->headingFont:(child==app->preview||child==app->log)?app->previewFont:app->font),TRUE);
  if(oldFont)DeleteObject(oldFont);if(oldTitle)DeleteObject(oldTitle);if(oldPreview)DeleteObject(oldPreview);
  if(app->listbox)SendMessageW(ListView_GetHeader(app->listbox),WM_SETFONT,reinterpret_cast<WPARAM>(app->font),TRUE);
}
void layout(App *app) {
  RECT r{};GetClientRect(app->window,&r);if(r.right<=0||r.bottom<=0)return;
  int dpi=app->dpi,w=MulDiv(r.right,96,dpi),h=MulDiv(r.bottom,96,dpi);
  auto move=[dpi](HWND hwnd,int x,int y,int width,int height){
    MoveWindow(hwnd,MulDiv(x,dpi,96),MulDiv(y,dpi,96),std::max(1,MulDiv(width,dpi,96)),std::max(1,MulDiv(height,dpi,96)),TRUE);
  };
  move(app->brand,22,8,440,21);move(app->heading,22,29,420,36);
  move(app->theme,w-248,25,104,32);move(app->formatHelp,w-137,25,115,32);
  move(app->sourceLabel,22,92,110,26);move(app->source,136,86,w-290,32);move(app->browse,w-145,86,123,32);
  move(app->destinationLabel,22,130,110,26);move(app->destination,136,124,w-290,32);move(app->choose,w-145,124,123,32);
  move(app->passLabel,22,168,157,26);move(app->password,183,164,180,30);
  move(app->preserve,375,164,170,30);move(app->limitLabel,555,168,140,26);move(app->limit,700,164,78,30);move(app->reload,790,164,122,30);
  move(app->sourceHash,922,164,148,30);
  int left=std::max(500,(w-56)*58/100),rightX=22+left+12,rightWidth=w-rightX-22;
  move(app->searchLabel,22,209,76,26);move(app->search,101,205,left-395,32);move(app->checkVisible,22+left-310,205,112,32);
  move(app->clearChecks,22+left-192,205,96,32);move(app->showFolders,22+left-90,205,90,32);
  move(app->clearLog,w-112,205,90,32);
  move(app->archiveLabel,22,244,170,23);move(app->choiceSummary,22+left-265,244,265,23);
  move(app->logLabel,rightX,244,rightWidth,23);
  int top=270,mainHeight=std::max(1,h-top-119),logHeight=std::max(78,(mainHeight-34)*55/100);
  int treeWidth=app->foldersVisible?155:0;
  ShowWindow(app->tree,app->foldersVisible?SW_SHOWNA:SW_HIDE);
  if(app->foldersVisible)move(app->tree,22,top,treeWidth,mainHeight);
  int listLeft=22+(treeWidth?treeWidth+7:0),listWidth=left-(treeWidth?treeWidth+7:0);
  move(app->listbox,listLeft,top,listWidth,mainHeight);
  if(app->tableWidth!=MulDiv(listWidth,dpi,96)){
    app->tableWidth=MulDiv(listWidth,dpi,96);
    std::array<int,5> widths{std::max(111,(listWidth-367)/2),std::max(140,(listWidth-367)/2),140,88,139};
    for(int i=0;i<5;++i)ListView_SetColumnWidth(app->listbox,i,MulDiv(widths[i],dpi,96));
  }
  move(app->log,rightX,top,rightWidth,logHeight);
  move(app->previewLabel,rightX,top+logHeight+6,rightWidth,24);
  move(app->preview,rightX,top+logHeight+31,rightWidth,std::max(1,mainHeight-logHeight-31));
  move(app->meter,22,h-111,w-262,18);move(app->progressText,w-231,h-114,209,24);
  move(app->selected,22,h-79,153,34);move(app->all,183,h-79,122,34);
  move(app->previewButton,313,h-79,103,34);move(app->verifyButton,424,h-79,111,34);
  move(app->pause,543,h-79,101,34);move(app->cancel,652,h-79,101,34);
  move(app->status,22,h-35,w-44,28);
}
LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
  auto app = reinterpret_cast<App *>(GetWindowLongPtrW(window, GWLP_USERDATA));
  switch (message) {
  case WM_CREATE: {
    app = new App{};
    app->window = window;
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    updateFonts(app,GetDpiForWindow(window));
    app->brand = create(app, L"STATIC", L"PHONEWAY TECHNICAL INSTITUTE", 0);
    app->heading = create(app, L"STATIC", L"File Unpacker", 0);
    SendMessageW(app->heading, WM_SETFONT,
                 reinterpret_cast<WPARAM>(app->headingFont), TRUE);
    app->sourceLabel=create(app,L"STATIC",L"Source",0,SourceLabel);
    app->destinationLabel=create(app,L"STATIC",L"Destination",0,DestinationLabel);
    app->source =
        create(app, L"EDIT", L"Choose or drop an archive",
               ES_READONLY | ES_AUTOHSCROLL, SourcePath, WS_EX_CLIENTEDGE);
    app->browse = create(app, L"BUTTON", L"Open archive", WS_TABSTOP, Browse);
    app->destination =
        create(app, L"EDIT", L"Choose an extraction destination",
               ES_READONLY | ES_AUTOHSCROLL, DestinationPath, WS_EX_CLIENTEDGE);
    app->choose = create(app, L"BUTTON", L"Folder…", WS_TABSTOP, Destination);
    app->passLabel = create(app, L"STATIC", L"Password (optional)", 0);
    app->password =
        create(app, L"EDIT", L"", WS_TABSTOP | ES_PASSWORD | ES_AUTOHSCROLL,
               Password, WS_EX_CLIENTEDGE);
    app->sourceHash = create(app,L"BUTTON",L"Source SHA-256",WS_TABSTOP,SourceHash);
    app->reload = create(app, L"BUTTON", L"Reload", WS_TABSTOP, Reload);
    app->search = create(app, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, Search,
                         WS_EX_CLIENTEDGE);
    app->searchLabel=create(app,L"STATIC",L"Filter",0,SearchLabel);
    app->preserve = create(app, L"BUTTON", L"Preserve folders",
                           WS_TABSTOP | BS_AUTOCHECKBOX, Preserve);
    SendMessageW(app->preserve, BM_SETCHECK, BST_CHECKED, 0);
    SetWindowSubclass(app->preserve,preserveProc,1,reinterpret_cast<DWORD_PTR>(app));
    app->limitLabel = create(app, L"STATIC", L"Output limit (GiB)", 0);
    app->limit = create(app, L"EDIT", L"64", WS_TABSTOP | ES_NUMBER, Limit,
                        WS_EX_CLIENTEDGE);
    app->tree = create(app, WC_TREEVIEWW, L"",
                       WS_TABSTOP | TVS_HASLINES | TVS_LINESATROOT |
                           TVS_HASBUTTONS | TVS_SHOWSELALWAYS,
                       FormatTree, WS_EX_CLIENTEDGE);
    app->meter = create(app, PROGRESS_CLASSW, L"", PBS_SMOOTH, Meter);
    SendMessageW(app->meter, PBM_SETRANGE32, 0, 1000);
    SetWindowSubclass(app->meter,meterProc,1,reinterpret_cast<DWORD_PTR>(app));
    app->formatHelp =
        create(app, L"BUTTON", L"Format support", WS_TABSTOP, FormatHelp);
    app->archiveLabel = create(app, L"STATIC", L"ARCHIVE CONTENTS", 0);
    app->previewLabel = create(app, L"STATIC", L"FILE PREVIEW", 0);
    app->listbox=create(app,WC_LISTVIEWW,L"",WS_TABSTOP|LVS_REPORT|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_NOSORTHEADER|WS_HSCROLL|WS_VSCROLL,ArchiveList);
    ListView_SetExtendedListViewStyle(app->listbox,LVS_EX_CHECKBOXES|LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
    for(int i=0;i<static_cast<int>(columnNames.size());++i){
      LVCOLUMNW column{};column.mask=LVCF_TEXT|LVCF_FMT|LVCF_WIDTH;
      column.pszText=const_cast<wchar_t*>(columnNames[i]);column.fmt=LVCFMT_LEFT;column.cx=100;
      ListView_InsertColumn(app->listbox,i,&column);
    }
    SetWindowSubclass(ListView_GetHeader(app->listbox),headerProc,1,reinterpret_cast<DWORD_PTR>(app));
    app->logLabel=create(app,L"STATIC",L"OPERATION LOG",0,LogLabel);
    app->log=create(app,L"EDIT",L"",WS_TABSTOP|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL,OperationLog,WS_EX_CLIENTEDGE);
    SendMessageW(app->log,WM_SETFONT,reinterpret_cast<WPARAM>(app->previewFont),TRUE);
    SendMessageW(app->log,EM_SETLIMITTEXT,65536,0);
    app->clearLog=create(app,L"BUTTON",L"Clear log",WS_TABSTOP,ClearLog);
    app->checkVisible=create(app,L"BUTTON",L"Check visible",WS_TABSTOP,CheckVisible);
    app->clearChecks=create(app,L"BUTTON",L"Clear checks",WS_TABSTOP,ClearChecks);
    app->showFolders=create(app,L"BUTTON",L"Folders",WS_TABSTOP,ShowFolders);
    app->choiceSummary=create(app,L"STATIC",L"0 checked",SS_RIGHT,ChoiceSummary);
    app->progressText=create(app,L"STATIC",L"0 B processed",SS_RIGHT,ProgressText);
    app->theme=create(app,L"BUTTON",L"Light",WS_TABSTOP,Theme);
    app->preview =
        create(app, L"EDIT", L"",
               WS_TABSTOP | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL |
                   ES_AUTOHSCROLL | WS_HSCROLL | WS_VSCROLL,
               PreviewText, WS_EX_CLIENTEDGE);
    SendMessageW(app->preview, WM_SETFONT,
                 reinterpret_cast<WPARAM>(app->previewFont), TRUE);
    app->previewButton =
        create(app, L"BUTTON", L"Preview", WS_TABSTOP, Preview);
    app->selected =
        create(app, L"BUTTON", L"Extract checked", WS_TABSTOP, Selected);
    app->all = create(app, L"BUTTON", L"Extract all", WS_TABSTOP, All);
    app->cancel = create(app, L"BUTTON", L"Cancel", WS_TABSTOP, Cancel);
    app->pause = create(app, L"BUTTON", L"Pause", WS_TABSTOP, PauseOperation);
    app->verifyButton =
        create(app, L"BUTTON", L"Verify", WS_TABSTOP, VerifyIntegrity);
    app->status = create(app, L"STATIC", L"Ready. Files are extracted locally.",
                         0, StatusText);
    DragAcceptFiles(window, TRUE);
    applyColors(app);
    report(app,L"Ready. Open a supported archive or firmware image.");
    setBusy(app, false);
    layout(app);
    return 0;
  }
  case WM_DPICHANGED:
    if(app){updateFonts(app,HIWORD(wparam));app->tableWidth=0;
      auto suggested=reinterpret_cast<const RECT*>(lparam);
      SetWindowPos(window,nullptr,suggested->left,suggested->top,suggested->right-suggested->left,suggested->bottom-suggested->top,SWP_NOZORDER|SWP_NOACTIVATE);
      layout(app);applyColors(app);
    }
    return 0;
  case WM_SIZE:
    if (app)
      layout(app);
    return 0;
  case WM_ERASEBKGND:
    if (app) {
      RECT r{};
      GetClientRect(window, &r);
      HDC dc = reinterpret_cast<HDC>(wparam);
      FillRect(dc,&r,app->dark?app->darkBackground:GetSysColorBrush(COLOR_WINDOW));
      r.bottom=MulDiv(72,app->dpi,96);
      FillRect(dc,&r,app->headerBrush);
      r.top=MulDiv(69,app->dpi,96);HBRUSH accent=CreateSolidBrush(RGB(49,183,123));FillRect(dc,&r,accent);DeleteObject(accent);
      return 1;
    }
    break;
  case WM_CTLCOLOREDIT:
  case WM_CTLCOLORSTATIC:
    if(app){
      auto child=reinterpret_cast<HWND>(lparam);HDC dc=reinterpret_cast<HDC>(wparam);
      if(child==app->brand||child==app->heading){SetBkColor(dc,RGB(19,41,58));SetTextColor(dc,RGB(248,250,252));return reinterpret_cast<LRESULT>(app->headerBrush);}
      bool input=child==app->source||child==app->destination||child==app->log||child==app->preview||child==app->password||child==app->search||child==app->limit;
      if(app->dark){SetTextColor(dc,inkColor(app));SetBkColor(dc,input?panelColor(app):RGB(21,31,37));return reinterpret_cast<LRESULT>(input?app->darkInput:app->darkBackground);}
    }
    break;
  case WM_DRAWITEM:
    if (app &&
        reinterpret_cast<DRAWITEMSTRUCT *>(lparam)->CtlType == ODT_BUTTON) {
      const auto &item = *reinterpret_cast<DRAWITEMSTRUCT *>(lparam);
      phoneway_ui::drawButton(item, RGB(24, 125, 82), app->dark||item.CtlID==Theme||item.CtlID==FormatHelp,
                              item.CtlID == Browse || item.CtlID == Selected ||
                                  item.CtlID == All);
      return TRUE;
    }
    break;
  case WM_GETMINMAXINFO:
    {int dpi=GetDpiForWindow(window);MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor);
    reinterpret_cast<MINMAXINFO *>(lparam)->ptMinTrackSize={
      std::min<LONG>(MulDiv(1100,dpi,96),monitor.rcWork.right-monitor.rcWork.left),
      std::min<LONG>(MulDiv(650,dpi,96),monitor.rcWork.bottom-monitor.rcWork.top)};}
    return 0;
  case WM_TIMER:
    if (app && wparam == 2) {
      KillTimer(window, 2);
      refreshEntries(app);
      return 0;
    }
    break;
  case WM_COMMAND:
    if (app && LOWORD(wparam) == Search && HIWORD(wparam) == EN_CHANGE) {
      KillTimer(window, 2);
      SetTimer(window, 2, 180, nullptr);
    }
    if (app && HIWORD(wparam) == BN_CLICKED) {
      switch (LOWORD(wparam)) {
      case Browse:
        browseSource(app);
        break;
      case SourceHash: launch(app,4); break;
      case Reload:
        if (!app->busy && !app->sourcePath.empty()) launch(app,0);
        break;
      case Destination:
        chooseDestination(app);
        break;
      case CheckVisible:checkVisible(app,true);break;
      case ClearChecks:checkVisible(app,false);break;
      case ClearLog:app->logBuffer.clear();SetWindowTextW(app->log,L"");break;
      case ShowFolders:
        app->foldersVisible=!app->foldersVisible;
        if(!app->foldersVisible){app->folderFilter.clear();auto root=TreeView_GetRoot(app->tree);if(root)TreeView_SelectItem(app->tree,root);refreshEntries(app);}
        SetWindowTextW(app->showFolders,app->foldersVisible?L"Hide tree":L"Folders");layout(app);break;
      case Theme:
        app->dark=!app->dark;SetWindowTextW(app->theme,app->dark?L"Light":L"Dark");applyColors(app);break;
      case Preserve:
        if(SendMessageW(app->preserve,BM_GETCHECK,0,0)!=BST_CHECKED)
          for(size_t i=0;i<app->entries.size();++i)if(app->entries[i].directory)app->checked[i]=false;
        refreshEntries(app);break;
      case Preview:
        launch(app, 1, previewSelection(app));
        break;
      case Selected:
        launch(app, 2, selections(app, false));
        break;
      case All:
        launch(app, 2, selections(app, true));
        break;
      case VerifyIntegrity:
        launch(app, 3);
        break;
      case PauseOperation:
        if (app->busy) {
          bool paused = app->operationControl.togglePause();
          SetWindowTextW(app->pause, paused ? L"Resume" : L"Pause");
          report(app,paused?L"Paused. Use Resume or Cancel.":L"Resuming…");
        }
        break;
      case Cancel:
        app->operationControl.cancel();
        report(app,L"Cancellation requested…");
        break;
      case FormatHelp:
        MessageBoxW(window,
                    L"ZIP / ZIP64, TAR and supported compressed streams, RAR / "
                    L"RAR5 and 7Z use libarchive. "
                    L"Password support depends on the archive format and "
                    L"encryption variant. Android sparse "
                    L"IMG can be expanded to a raw image. Single-device raw "
                    L"super images support slot-0 logical partition "
                    L"extraction.\n\nRaw filesystem "
                    L"parsing, PAC, OZIP, CPB and MBN extraction require dedicated parsers. "
                    L"OPS packages are listed and extracted automatically, including encrypted manifests and Sahara loaders. OFP: genuine ZIP wrappers use the archive password. Native Qualcomm OFP opens sector-offset and byte-offset packages, including encrypted manifests. A qc:<32 hex key>:<32 hex IV> credential can still be entered in Password, then Reload. MediaTek OFP packages are listed and extracted from the footer table. Full Android OTA major 2 / minor 0 payloads with contiguous REPLACE/BZIP2/XZ/ZERO operations can be extracted; delta OTA payloads are unsupported.",
                    L"Format support and About", MB_OK | MB_ICONINFORMATION);
        break;
      }
    }
    return 0;
  case WM_NOTIFY:
    if(app){
      auto header=reinterpret_cast<NMHDR*>(lparam);
      if(header->idFrom==FormatTree&&header->code==TVN_SELCHANGEDW){
        app->folderFilter=selectedFolder(app,reinterpret_cast<NMTREEVIEWW*>(lparam)->itemNew.hItem);
        refreshEntries(app);return 0;
      }
      if(header->idFrom==ArchiveList){
        if(header->code==LVN_ITEMCHANGING&&!app->rebuilding){
          auto change=reinterpret_cast<NMLISTVIEW*>(lparam);
          if((change->uChanged&LVIF_STATE)&&change->iItem>=0&&static_cast<size_t>(change->iItem)<app->visible.size()&&
             (change->uNewState&LVIS_STATEIMAGEMASK)==INDEXTOSTATEIMAGEMASK(2)&&!eligible(app,app->entries[app->visible[change->iItem]]))
            return TRUE;
        }
        if(header->code==LVN_ITEMCHANGED&&!app->rebuilding){
          auto change=reinterpret_cast<NMLISTVIEW*>(lparam);
          if((change->uChanged&LVIF_STATE)&&((change->uOldState^change->uNewState)&LVIS_STATEIMAGEMASK)&&change->iItem>=0&&static_cast<size_t>(change->iItem)<app->visible.size()){
            app->checked[app->visible[change->iItem]]=(change->uNewState&LVIS_STATEIMAGEMASK)==INDEXTOSTATEIMAGEMASK(2);
            updateChoice(app);
          }
          return 0;
        }
        if(header->code==NM_DBLCLK&&!app->busy){launch(app,1,previewSelection(app));return 0;}
        if(header->code==NM_CUSTOMDRAW){
          auto draw=reinterpret_cast<NMLVCUSTOMDRAW*>(lparam);
          if(draw->nmcd.dwDrawStage==CDDS_PREPAINT)return CDRF_NOTIFYITEMDRAW;
          if(draw->nmcd.dwDrawStage==CDDS_ITEMPREPAINT)return CDRF_NOTIFYSUBITEMDRAW;
          if(draw->nmcd.dwDrawStage==(CDDS_ITEMPREPAINT|CDDS_SUBITEM)){
            auto row=static_cast<int>(draw->nmcd.dwItemSpec);auto col=draw->iSubItem;
            if(row<0||static_cast<size_t>(row)>=app->visible.size()||col<0||col>=5)return CDRF_DODEFAULT;
            const auto& entry=app->entries[app->visible[row]];
            RECT cell{};if(!ListView_GetSubItemRect(app->listbox,row,col,LVIR_BOUNDS,&cell))return CDRF_DODEFAULT;
            if(!col)cell.right=cell.left+ListView_GetColumnWidth(app->listbox,0);
            bool selected=(ListView_GetItemState(app->listbox,row,LVIS_SELECTED)&LVIS_SELECTED)!=0;
            bool checked=ListView_GetCheckState(app->listbox,row)!=FALSE;
            COLORREF bg=selected?(app->dark?RGB(47,81,75):RGB(214,237,226)):
              app->dark?(row%2?RGB(35,51,57):RGB(29,43,49)):(row%2?RGB(239,247,243):RGB(255,255,255));
            HDC dc=draw->nmcd.hdc;HBRUSH fill=CreateSolidBrush(bg);FillRect(dc,&cell,fill);DeleteObject(fill);
            int margin=MulDiv(5,app->dpi,96);RECT textRect=cell;textRect.left+=margin;textRect.right-=margin;
            if(!col){
              auto stateImages=ListView_GetImageList(app->listbox,LVSIL_STATE);int iw=0,ih=0;
              if(stateImages&&ImageList_GetIconSize(stateImages,&iw,&ih)){
                int box=std::min(iw,ih)-2;int x=cell.left+2,y=cell.top+(cell.bottom-cell.top-box)/2;
                HBRUSH checkbox=CreateSolidBrush(checked?RGB(36,164,112):(app->dark?RGB(24,35,42):RGB(255,255,255)));
                HPEN border=CreatePen(PS_SOLID,1,RGB(108,146,137));auto ob=SelectObject(dc,checkbox),op=SelectObject(dc,border);
                RoundRect(dc,x,y,x+box,y+box,4,4);SelectObject(dc,ob);SelectObject(dc,op);DeleteObject(checkbox);DeleteObject(border);
                if(checked){
                  HPEN tick=CreatePen(PS_SOLID,std::max(1,MulDiv(2,app->dpi,96)),RGB(255,255,255));op=SelectObject(dc,tick);
                  MoveToEx(dc,x+box/4,y+box/2,nullptr);LineTo(dc,x+box/2,y+3*box/4);LineTo(dc,x+7*box/8,y+box/4);SelectObject(dc,op);DeleteObject(tick);
                }
                textRect.left+=iw+margin;
              }
            }
            auto fields=cells(entry,app->partitionTable);SetBkMode(dc,TRANSPARENT);
            COLORREF ink=inkColor(app);
            if(!eligible(app,entry))ink=app->dark?RGB(151,162,162):RGB(101,112,111);
            else if(entry.sourceOffset && col==(app->partitionTable?4:2))ink=app->dark?RGB(107,223,171):RGB(21,116,74);
            SetTextColor(dc,ink);auto font=SelectObject(dc,app->font);
            DrawTextW(dc,fields[col].c_str(),-1,&textRect,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(dc,font);
            HPEN line=CreatePen(PS_SOLID,1,app->dark?RGB(49,70,75):RGB(211,225,220));auto op=SelectObject(dc,line);
            MoveToEx(dc,cell.right-1,cell.top,nullptr);LineTo(dc,cell.right-1,cell.bottom);SelectObject(dc,op);DeleteObject(line);
            if(selected&&!col&&GetFocus()==app->listbox){RECT focus=cell;InflateRect(&focus,-2,-2);DrawFocusRect(dc,&focus);}
            return CDRF_SKIPDEFAULT;
          }
        }
      }
    }
    break;
  case WM_DROPFILES: {
    HDROP drop = reinterpret_cast<HDROP>(wparam);
    if (app && !app->busy) {
      UINT n = DragQueryFileW(drop, 0, nullptr, 0);
      std::wstring path(n + 1, L'\0');
      DragQueryFileW(drop, 0, path.data(), n + 1);
      path.resize(n);
      sourceSelected(app, path);
    }
    DragFinish(drop);
    return 0;
  }
  case entryMessage:{std::unique_ptr<std::wstring> line(reinterpret_cast<std::wstring*>(lparam));if(app&&line)appendLog(app,*line);return 0;}
  case progressMessage:
    if (app&&!app->operationControl.paused()) {
      auto progressText=std::to_wstring(wparam)+(app->hashing?L" bytes hashed":app->verifying?L" bytes verified":L" bytes extracted");
      std::wstring meterText=sizeLabel(static_cast<int64_t>(wparam))+L" processed";
      if(app->totalKnown&&app->progressTotal){
        int percentage=static_cast<int>(std::min(1000.0,1000.0*static_cast<double>(wparam)/app->progressTotal));
        SendMessageW(app->meter,PBM_SETPOS,percentage,0);
        progressText+=L"  |  "+std::to_wstring(percentage/10)+L"%";
        meterText=std::to_wstring(percentage/10)+L"%  |  "+sizeLabel(static_cast<int64_t>(wparam));
      }
      SetWindowTextW(app->progressText,meterText.c_str());
      report(app,progressText,false);
      auto now=std::chrono::steady_clock::now();
      if(wparam>=app->lastLogged+8*1024*1024||now-app->logTime>=std::chrono::seconds(1)){
        appendLog(app,progressText);app->lastLogged=wparam;app->logTime=now;
      }
    }
    return 0;
  case complete: {
    std::unique_ptr<Completion> result(reinterpret_cast<Completion *>(lparam));
    if (app) {
      if (app->worker.joinable())
        app->worker.join();
      setBusy(app, false);
      if (result->listing) {
        app->partitionTable=isOps(app->sourcePath)||(isOfp(app->sourcePath)&&!result->ofpZip);
        SetWindowTextW(app->archiveLabel,app->partitionTable?L"PARTITION TABLE":L"ARCHIVE CONTENTS");
        for(int i:{2,4}){
          LVCOLUMNW col{};col.mask=LVCF_TEXT;
          col.pszText=const_cast<wchar_t*>(app->partitionTable?(i==2?L"StartAddr":L"Source offset"):columnNames[i]);
          ListView_SetColumn(app->listbox,i,&col);
        }
        if(app->partitionTable){
          if(!result->success)result->preview+=L"Partition table unavailable\r\n"+result->text;
          SetWindowTextW(app->preview,result->preview.c_str());
        }
        app->entries = std::move(result->entries);
        app->checked.clear();app->checked.reserve(app->entries.size());
        for(const auto& entry:app->entries)app->checked.push_back(eligible(app,entry));
        rebuildTree(app);
        if(result->ofpZip)appendLog(app,L"OFP ZIP wrapper detected: genuine ZIP records are being read. Supply the authorized archive password if required.");
        if(result->success&&std::any_of(app->entries.begin(),app->entries.end(),[](const auto& entry){return entry.partition;}))appendLog(app,L"Source offsets are displayed only for validated contiguous firmware entries.");
      }
      if (result->previewing)
        SetWindowTextW(app->preview, result->preview.c_str());
      if(app->hashing && result->success){
        SendMessageW(app->meter,PBM_SETPOS,1000,0);
        SetWindowTextW(app->progressText,L"100%  |  Hashed");
      }
      if((result->extraction||result->verification)&&result->success){
        SendMessageW(app->meter,PBM_SETPOS,1000,0);
        SetWindowTextW(app->progressText,(L"100%  |  "+sizeLabel(static_cast<int64_t>(result->processed))).c_str());
        appendLog(app,sizeLabel(static_cast<int64_t>(result->processed))+(result->verification?L" verified.":L" extracted."));
      }
      if (result->extraction) {
        SetWindowTextW(app->preview,
                       (L"EXTRACTION REPORT\r\n\r\n" + result->text +
                        L"\r\nDestination: " + app->destinationPath.wstring())
                           .c_str());
      }
      report(app,result->text);
    }
    return 0;
  }
  case WM_CLOSE:
    if (app && app->busy) {
      app->operationControl.cancel();
      report(app,L"Wait for the current operation to finish before closing.");
      return 0;
    }
    break;
  case WM_DESTROY:
    PostQuitMessage(0);
    return 0;
  case WM_NCDESTROY:
    // Child subclasses retain the application context until the children are destroyed.
    SetWindowLongPtrW(window, GWLP_USERDATA, 0);
    delete app;
    break;
  }
  return DefWindowProcW(window, message, wparam, lparam);
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
  SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_LISTVIEW_CLASSES|ICC_TREEVIEW_CLASSES|ICC_PROGRESS_CLASS};
  InitCommonControlsEx(&controls);
  WNDCLASSW cls{};
  cls.lpfnWndProc = proc;
  cls.hInstance = instance;
  cls.lpszClassName = L"PhonewayFileUnpacker";
  cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
  cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  if (!RegisterClassW(&cls))
    return 1;
  HWND window = CreateWindowExW(0, cls.lpszClassName, L"Phoneway File Unpacker",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, MulDiv(1320,GetDpiForSystem(),96), MulDiv(800,GetDpiForSystem(),96),
                                nullptr, nullptr, instance, nullptr);
  if (!window)
    return 1;
  ShowWindow(window, show);
  UpdateWindow(window);
  auto app = reinterpret_cast<App *>(GetWindowLongPtrW(window, GWLP_USERDATA));
  int count = 0;
  wchar_t **arguments = CommandLineToArgvW(GetCommandLineW(), &count);
  if (arguments) {
    if (count >= 3) {
      app->destinationPath = arguments[2];
      SetWindowTextW(app->destination, app->destinationPath.c_str());
    }
    if (count >= 2)
      sourceSelected(app, arguments[1]);
    LocalFree(arguments);
  }
  MSG message{};
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    if (!IsDialogMessageW(window, &message)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
  }
  CoUninitialize();
  return static_cast<int>(message.wParam);
}
