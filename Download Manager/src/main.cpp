#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "download.h"
#include "history.h"
#include "queue_store.h"
#include "phoneway_style.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <commctrl.h>
#include <commdlg.h>
#include <cwctype>
#include <fstream>
#include <iomanip>
#include <memory>
#include <ole2.h>
#include <gdiplus.h>
#include <optional>
#include <shellapi.h>
#include <shlobj.h>
#include <sstream>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <vector>
#include <windowsx.h>

namespace {
using namespace downloader;
constexpr UINT progressMsg = WM_APP + 1, completionMsg = WM_APP + 2;
enum {
  UrlInput = 101,
  HashInput,
  Folder,
  Add,
  Queue,
  Pause,
  Resume,
  Cancel,
  Remove,
  OpenLink,
  Status,
  Meter,
  Destination,
  Category,
  CategoryFolders,
  Schedule,
  Bandwidth,
  PasteUrl,
  ImportList,
  ExportList,
  History,
  Details,
  Theme,
  Help,
  Sound,
  Summary,
  ParallelLimit,
  Connections,
  NewTransfer=200, PauseAll, ResumeAll, RemoveCompleted, Options, Scheduler,
  SidebarTitle, ListTitle, FindTransfer
};
enum class QueueState { Queued, Active, Paused, Completed, Cancelled, Failed };
struct Item {
  size_t id = 0;
  Task task;
  QueueState state = QueueState::Queued;
  Progress progress;
  std::wstring status = L"Queued";
  std::wstring category = L"Other";
  std::chrono::steady_clock::time_point notBefore{};
  std::vector<std::wstring> events;
  bool restored=false;
};
struct Completion {
  Task task;
  Result result;
};
struct Transfer {
  std::atomic<Action> action{Action::Continue};
  std::thread worker;
  ~Transfer() {
    if (worker.joinable())
      worker.join();
  }
};
struct App {
  HWND window{}, brand{}, heading{}, url{}, hash{}, folder{}, destination{},
      add{}, queue{}, pause{}, resume{}, cancel{}, remove{}, open{}, status{},
      meter{}, urlLabel{}, hashLabel{}, category{}, categoryFolders{},
      schedule{}, bandwidth{}, scheduleLabel{}, bandwidthLabel{}, paste{},
      importList{}, exportList{}, history{}, details{}, theme{}, help{},
      sound{}, summary{}, parallelLabel{}, parallel{}, connectionLabel{},
      connections{}, newTransfer{}, pauseAll{}, resumeAll{}, removeCompleted{},
      options{}, scheduler{}, sidebarTitle{}, listTitle{}, findTransfer{};
  std::wstring query;
  HIMAGELIST fileIcons{};
  bool expandedOptions=false, rebuilding=false, queueHeld=false;
  int tableWidth=0;
  int sortColumn=-1;
  bool sortAscending=true;
  HFONT body{}, title{};
  UINT dpi=96;
  HBRUSH headerBrush = CreateSolidBrush(RGB(19, 41, 58));
  HBRUSH darkBrush = CreateSolidBrush(RGB(18, 30, 43)),
         darkInput = CreateSolidBrush(RGB(33, 49, 64));
  std::filesystem::path directory;
  std::vector<Item> items;
  std::vector<size_t> visible;
  std::array<int, 12> categoryCounts{};
  std::vector<std::wstring> completedHistory;
  uint64_t completedBytes = 0;
  size_t sessionCompleted=0;
  std::filesystem::path historyPath,queuePath;
  HANDLE queueLock=INVALID_HANDLE_VALUE;
  std::unordered_map<size_t, std::unique_ptr<Transfer>> transfers;
  size_t nextId = 1;
  bool closing = false;
  bool dark = true;
  ~App() {
    for (auto &[id, transfer] : transfers)
      transfer->action = Action::Cancel;
    transfers.clear();
    if(queueLock!=INVALID_HANDLE_VALUE)CloseHandle(queueLock);
    if(fileIcons)ImageList_Destroy(fileIcons);
    if (body)
      DeleteObject(body);
    if (title)
      DeleteObject(title);
    if (headerBrush)
      DeleteObject(headerBrush);
    if (darkBrush)
      DeleteObject(darkBrush);
    if (darkInput)
      DeleteObject(darkInput);
  }
};
std::wstring getText(HWND hwnd) {
  std::wstring value(static_cast<size_t>(GetWindowTextLengthW(hwnd)) + 1,
                     L'\0');
  GetWindowTextW(hwnd, value.data(), static_cast<int>(value.size()));
  value.resize(wcslen(value.c_str()));
  return value;
}
std::wstring trim(std::wstring value) {
  auto first = value.find_first_not_of(L" \t\r\n");
  if (first == value.npos)
    return {};
  return value.substr(first, value.find_last_not_of(L" \t\r\n") - first + 1);
}
void report(App *app, const std::wstring &status) {
  SetWindowTextW(app->status, status.c_str());
}
void error(App *app, const std::exception &ex) {
  std::string message(ex.what());
  report(app, std::wstring(message.begin(), message.end()));
}
std::wstring sizeText(double bytes) {
  std::wostringstream output;
  output << std::fixed << std::setprecision(1);
  if (bytes >= 1073741824)
    output << bytes / 1073741824 << L" GiB";
  else if (bytes >= 1048576)
    output << bytes / 1048576 << L" MiB";
  else if (bytes >= 1024)
    output << bytes / 1024 << L" KiB";
  else
    output << std::setprecision(0) << bytes << L" B";
  return output.str();
}
std::optional<size_t> selection(App *app) {
  auto index=ListView_GetNextItem(app->queue,-1,LVNI_SELECTED);
  if (index < 0 || static_cast<size_t>(index) >= app->visible.size())
    return {};
  return app->visible[static_cast<size_t>(index)];
}
std::wstring categoryFor(const std::wstring &filename) {
  auto extension = std::filesystem::path(filename).extension().wstring();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 towlower);
  if (extension == L".zip" || extension == L".rar" || extension == L".7z" ||
      extension == L".tar" || extension == L".gz" || extension == L".xz" ||
      extension == L".img")
    return L"Archives";
  if (extension == L".pdf" || extension == L".docx" || extension == L".txt" ||
      extension == L".csv" || extension == L".xlsx")
    return L"Documents";
  if (extension == L".png" || extension == L".jpeg" || extension == L".jpg" ||
      extension == L".webp")
    return L"Images";
  if (extension == L".mp4" || extension == L".mkv" || extension == L".mov")
    return L"Video";
  if (extension == L".mp3" || extension == L".wav" || extension == L".flac")
    return L"Audio";
  if (extension == L".exe" || extension == L".msi" || extension == L".apk")
    return L"Software";
  return L"Other";
}
std::wstring etaText(const Progress &progress) {
  if (!progress.knownTotal || progress.bytesPerSecond <= 0 ||
      progress.received > progress.total)
    return L"";
  double seconds =
      (progress.total - progress.received) / progress.bytesPerSecond;
  if (!std::isfinite(seconds) || seconds > 604800)
    return L"";
  auto value = static_cast<uint64_t>(std::ceil(seconds));
  return std::to_wstring(value / 60) + L"m " + std::to_wstring(value % 60) +
         L"s remaining";
}
constexpr std::array<const wchar_t*,12> categoryLabels{L"All transfers",L"Downloading",L"Unfinished",L"Completed",L"Queued",L"Archives",L"Documents",L"Images",L"Video",L"Audio",L"Software",L"Other"};
constexpr int categoryStart=5;
constexpr std::array<const wchar_t*,7> columnLabels{L"File name",L"Size",L"Status / progress",L"Time left",L"Speed",L"Category",L"Received"};
std::wstring fileSize(const Item& item){
  if(item.state==QueueState::Completed)return sizeText(static_cast<double>(item.task.received));
  if(item.progress.knownTotal)return sizeText(static_cast<double>(item.progress.total));
  return L"—";
}
std::wstring rowStatus(const Item& item){
  if(item.state==QueueState::Completed)return L"Complete";
  if(item.state==QueueState::Active&&item.progress.knownTotal&&item.progress.total){
    auto percent=std::min(100.0,100.0*static_cast<double>(item.progress.received)/item.progress.total);
    std::wostringstream value;value<<std::fixed<<std::setprecision(1)<<percent<<L"%  "<<(item.status.starts_with(L"Downloading")?L"Active":item.status);
    return value.str();
  }
  return item.status;
}
std::array<std::wstring,7> rowCells(const Item& item){
  auto eta=item.state==QueueState::Active?etaText(item.progress):L"";
  if(eta.ends_with(L" remaining"))eta.resize(eta.size()-10);
  return {item.task.destination.filename().wstring(),fileSize(item),rowStatus(item),
    eta.empty()?L"—":eta,
    item.state==QueueState::Active&&item.progress.bytesPerSecond>0?sizeText(item.progress.bytesPerSecond)+L"/s":L"—",
    item.category,sizeText(static_cast<double>(item.state==QueueState::Active?item.progress.received:item.task.received))};
}
bool matchesFilter(const Item& item,int filter){
  switch(filter){
    case 0:return true;
    case 1:return item.state==QueueState::Active;
    case 2:return item.state!=QueueState::Completed&&item.state!=QueueState::Cancelled;
    case 3:return item.state==QueueState::Completed;
    case 4:return item.state==QueueState::Queued;
    default:return filter>=categoryStart&&filter<static_cast<int>(categoryLabels.size())&&item.category==categoryLabels[filter];
  }
}
int activeFilter(App* app){
  auto index=SendMessageW(app->category,LB_GETCURSEL,0,0);
  return index==LB_ERR?0:static_cast<int>(index);
}
void setSelected(App* app,int row){
  ListView_SetItemState(app->queue,-1,0,LVIS_SELECTED|LVIS_FOCUSED);
  if(row>=0){ListView_SetItemState(app->queue,row,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);ListView_EnsureVisible(app->queue,row,FALSE);}
}
int iconFor(const Item& item){
  for(size_t i=categoryStart;i<categoryLabels.size();++i)
    if(item.category==categoryLabels[i])return static_cast<int>(i-categoryStart);
  return 6;
}
void fillRow(App* app,int row,const Item& item,bool insert){
  auto cells=rowCells(item);
  if(insert){
    LVITEMW record{};record.mask=LVIF_TEXT|LVIF_IMAGE;record.iItem=row;
    record.pszText=cells[0].data();record.iImage=iconFor(item);
    ListView_InsertItem(app->queue,&record);
  }
  for(int column=insert?1:0;column<static_cast<int>(cells.size());++column)
    ListView_SetItemText(app->queue,row,column,cells[column].data());
}
void display(App *app) {
  auto selected = selection(app);
  bool active = selected && app->items[*selected].state == QueueState::Active;
  bool paused =
      selected && (app->items[*selected].state == QueueState::Paused ||
                   app->items[*selected].state == QueueState::Failed ||
                   app->items[*selected].state == QueueState::Cancelled);
  EnableWindow(app->pause, active);
  EnableWindow(app->resume, paused);
  EnableWindow(app->cancel,
               selected && (active ||
                            app->items[*selected].state == QueueState::Queued ||
                            app->items[*selected].state == QueueState::Paused ||
                            app->items[*selected].state == QueueState::Failed));
  EnableWindow(app->remove, selected && !active);
  EnableWindow(app->open, selected.has_value());
  EnableWindow(app->details, selected.has_value());
  bool live=std::any_of(app->items.begin(),app->items.end(),[](const auto& item){return item.state==QueueState::Active||item.state==QueueState::Queued;});
  bool pausedAny=std::any_of(app->items.begin(),app->items.end(),[](const auto& item){return item.state==QueueState::Paused;});
  EnableWindow(app->pauseAll,live&&!app->queueHeld);
  EnableWindow(app->resumeAll,(pausedAny||(app->queueHeld&&live))&&(!app->queueHeld||app->transfers.empty()));
  EnableWindow(app->removeCompleted,std::any_of(app->items.begin(),app->items.end(),[](const auto& item){return item.state==QueueState::Completed;}));
  if(app->listTitle)SetWindowTextW(app->listTitle,categoryLabels[activeFilter(app)]);
  app->categoryCounts.fill(0);
  for(const auto& job:app->items)
    for(int i=0;i<static_cast<int>(categoryLabels.size());++i)
      if(matchesFilter(job,i))++app->categoryCounts[static_cast<size_t>(i)];
  if(app->category)InvalidateRect(app->category,nullptr,FALSE);
  if (app->summary)
    SetWindowTextW(
        app->summary,
        (std::to_wstring(app->items.size()) + L" items  |  " +
         std::to_wstring(app->sessionCompleted) + L" completed  |  " +
         sizeText(static_cast<double>(app->completedBytes)) + L" delivered")
            .c_str());
  if (selected) {
    const auto &item = app->items[*selected];
    report(app, item.status);
    int position = 0;
    if (item.state == QueueState::Completed)
      position = 1000;
    else if (item.progress.knownTotal && item.progress.total)
      position = static_cast<int>(1000.0 *
                                  static_cast<double>(item.progress.received) /
                                  item.progress.total);
    SendMessageW(app->meter, PBM_SETPOS, position, 0);
  } else {
    SendMessageW(app->meter, PBM_SETPOS, 0, 0);
    report(app, L"Ready. Add a direct HTTP or HTTPS file link.");
  }
}
bool visibleTransfer(const App* app, const Item& item, int filter) {
  if (!matchesFilter(item,filter)) return false;
  if (app->query.empty()) return true;
  auto name = item.task.destination.filename().wstring();
  // Support exact extensions and category filters without exposing URLs or local paths.
  if(app->query.starts_with(L"ext:")){
    auto ext=item.task.destination.extension().wstring();
    auto wanted=app->query.substr(4);
    if(!wanted.empty() && wanted.front()!=L'.')wanted.insert(wanted.begin(),L'.');
    return !wanted.empty() && CompareStringOrdinal(ext.c_str(),-1,wanted.c_str(),-1,TRUE)==CSTR_EQUAL;
  }
  if(app->query.starts_with(L"category:"))
    return CompareStringOrdinal(item.category.c_str(),-1,app->query.c_str()+9,-1,TRUE)==CSTR_EQUAL;
  return FindStringOrdinal(FIND_FROMSTART,name.c_str(),-1,app->query.c_str(),-1,TRUE)>=0;
}
void rebuildQueue(App *app, std::optional<size_t> preferred = {}) {
  if (!app->queue)return;
  if(!preferred)preferred=selection(app);
  const int filter=activeFilter(app);
  app->rebuilding=true;
  SendMessageW(app->queue,WM_SETREDRAW,FALSE,0);
  ListView_DeleteAllItems(app->queue);
  app->visible.clear();
  for(size_t i=0;i<app->items.size();++i)if(visibleTransfer(app,app->items[i],filter))app->visible.push_back(i);
  if(app->sortColumn>=0){
    const auto numeric=[&](const Item& item)->double{
      switch(app->sortColumn){
        case 1:return item.state==QueueState::Completed?static_cast<double>(item.task.received):item.progress.knownTotal?static_cast<double>(item.progress.total):-1;
        case 2:return static_cast<int>(item.state);
        case 3:return item.state==QueueState::Active&&item.progress.knownTotal&&item.progress.received<=item.progress.total&&item.progress.bytesPerSecond>0?static_cast<double>(item.progress.total-item.progress.received)/item.progress.bytesPerSecond:-1;
        case 4:return item.state==QueueState::Active?item.progress.bytesPerSecond:0;
        default:return static_cast<double>(item.state==QueueState::Active?item.progress.received:item.task.received);
      }
    };
    std::stable_sort(app->visible.begin(),app->visible.end(),[&](size_t a,size_t b){
      const auto& left=app->items[app->sortAscending?a:b];const auto& right=app->items[app->sortAscending?b:a];
      if(app->sortColumn==0)return _wcsicmp(left.task.destination.filename().c_str(),right.task.destination.filename().c_str())<0;
      if(app->sortColumn==5)return left.category<right.category;
      return numeric(left)<numeric(right);
    });
  }
  int selectedRow=-1;
  for(int row=0;row<static_cast<int>(app->visible.size());++row){
    auto i=app->visible[row];fillRow(app,row,app->items[i],true);
    if(preferred&&*preferred==i)selectedRow=row;
  }
  setSelected(app,selectedRow);
  SendMessageW(app->queue,WM_SETREDRAW,TRUE,0);
  InvalidateRect(app->queue,nullptr,FALSE);
  app->rebuilding=false;display(app);
}
void updateRow(App *app,size_t index){
  auto found=std::find(app->visible.begin(),app->visible.end(),index);
  bool match=visibleTransfer(app,app->items[index],activeFilter(app));
  if(match!=(found!=app->visible.end())){rebuildQueue(app);return;}
  if(match)fillRow(app,static_cast<int>(std::distance(app->visible.begin(),found)),app->items[index],false);
  display(app);
}
uint64_t unixMilliseconds(){
  return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::system_clock::now().time_since_epoch()).count());
}
bool persistQueue(App* app){
  if(app->queuePath.empty())return false;
  using namespace std::chrono;
  try{
    std::vector<QueueRecord> records;
    auto now=steady_clock::now();auto wall=unixMilliseconds();
    for(const auto& item:app->items){
      if(item.state==QueueState::Completed||item.state==QueueState::Cancelled)continue;
      auto delay=item.notBefore>now?duration_cast<milliseconds>(item.notBefore-now).count():0;
      records.push_back({item.task,wall+static_cast<uint64_t>(delay)});
    }
    saveQueue(app->queuePath,records);
    return true;
  }catch(const std::exception&){report(app,L"Unable to save protected download queue.");return false;}
}
void persistQueueSoon(App* app){
  if(app->window)SetTimer(app->window,3,350,nullptr);
}
void restoreQueue(App* app){
  if(app->queuePath.empty())return;
  try{
    if(!app->queuePath.parent_path().empty())std::filesystem::create_directories(app->queuePath.parent_path());
    auto lockPath=app->queuePath;lockPath+=L".lock";
    app->queueLock=CreateFileW(lockPath.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    BY_HANDLE_FILE_INFORMATION info{};
    if(app->queueLock==INVALID_HANDLE_VALUE||!GetFileInformationByHandle(app->queueLock,&info)||
       info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)){
      if(app->queueLock!=INVALID_HANDLE_VALUE){CloseHandle(app->queueLock);app->queueLock=INVALID_HANDLE_VALUE;}
      app->queuePath.clear();report(app,L"Protected queue is unavailable or in use. This session is temporary.");return;
    }
  }catch(const std::exception&){app->queuePath.clear();report(app,L"Protected queue storage is unavailable.");return;}

  using namespace std::chrono;
  try{
    auto records=loadQueue(app->queuePath);
    size_t skipped=0;
    for(auto& record:records){
      if(std::filesystem::exists(record.task.destination)){++skipped;continue;}
      Item item;item.id=app->nextId++;
      item.category=categoryFor(record.task.destination.filename().wstring());
      item.task=std::move(record.task);item.state=QueueState::Paused;item.restored=true;
      item.progress.received=item.task.received;
      auto wall=unixMilliseconds();
      uint64_t delay=record.dueUnixMilliseconds>wall?record.dueUnixMilliseconds-wall:0;
      delay=std::min<uint64_t>(delay,604800000);
      item.notBefore=steady_clock::now()+milliseconds(delay);
      item.status=delay?L"Restored scheduled job. Choose Resume.":L"Restored job. Choose Resume.";
      item.events.push_back(item.status);
      app->items.push_back(std::move(item));
    }
    if(!app->items.empty())rebuildQueue(app,0);
    if(skipped)report(app,L"Some stored jobs were skipped because their destination already exists.");
  }catch(const std::exception&){app->queuePath.clear();CloseHandle(app->queueLock);app->queueLock=INVALID_HANDLE_VALUE;report(app,L"Protected queue could not be reopened. The original queue file is preserved.");}
}
std::optional<size_t> itemIndex(App *app, size_t id) {
  auto found = std::find_if(app->items.begin(), app->items.end(),
                            [&](const auto &item) { return item.id == id; });
  if (found == app->items.end())
    return {};
  return static_cast<size_t>(found - app->items.begin());
}
void advance(App *app) {
  if (app->closing||app->queueHeld)
    return;
  auto selected = SendMessageW(app->parallel, CB_GETCURSEL, 0, 0);
  size_t maximum = selected >= 0 ? static_cast<size_t>(selected) + 1 : 1;
  for (size_t index = 0;
       index < app->items.size() && app->transfers.size() < maximum; ++index) {
    auto &item = app->items[index];
    if (item.state != QueueState::Queued ||
        std::chrono::steady_clock::now() < item.notBefore)
      continue;
    auto transfer = std::make_unique<Transfer>();
    auto *active = transfer.get();
    const size_t id = item.id;
    app->transfers.emplace(id, std::move(transfer));
    try {
      active->worker =
          std::thread([app, active, id, task = item.task]() mutable {
            auto last = std::chrono::steady_clock::time_point{};
            auto result = run(task, [&](const Progress &progress) {
              auto now = std::chrono::steady_clock::now();
              if (now - last > std::chrono::milliseconds(150) ||
                  progress.message != L"Downloading…") {
                auto message = std::make_unique<Progress>(progress);
                if (PostMessageW(app->window, progressMsg, id,
                                 reinterpret_cast<LPARAM>(message.get())))
                  message.release();
                last = now;
              }
              return active->action.load();
            });
            auto completion = std::make_unique<Completion>(
                Completion{std::move(task), std::move(result)});
            if (PostMessageW(app->window, completionMsg, id,
                             reinterpret_cast<LPARAM>(completion.get())))
              completion.release();
            else if (completion->task.ownsPartial)
              discardPartial(completion->task);
          });
    } catch (...) {
      app->transfers.erase(id);
      throw;
    }
    item.state = QueueState::Active;
    item.status = L"Connecting…";
    item.events.push_back(item.status);
    updateRow(app, index);
  }
}
uint64_t setting(HWND control, uint64_t maximum, const char *message) {
  auto value = trim(getText(control));
  size_t length = 0;
  try {
    auto number = std::stoull(value, &length);
    if (length != value.size() || number > maximum)
      throw std::runtime_error(message);
    return number;
  } catch (...) {
    throw std::runtime_error(message);
  }
}
void addTask(App *app, std::wstring address, std::wstring hash) {
  address = trim(std::move(address));
  auto parsed = parseUrl(address);
  if (!validHash(hash))
    throw std::runtime_error(
        "Enter a 64-character SHA-256 checksum or leave it blank.");
  if (app->directory.empty())
    throw std::runtime_error("Choose a destination folder first.");
  Task task;
  task.url = address;
  const auto category = categoryFor(parsed.filename);
  auto folder = app->directory;
  if (SendMessageW(app->categoryFolders, BM_GETCHECK, 0, 0) == BST_CHECKED) {
    folder /= category;
    if (!CreateDirectoryW(folder.c_str(), nullptr) &&
        GetLastError() != ERROR_ALREADY_EXISTS)
      throw std::runtime_error("Unable to create the category folder.");
    auto attributes = GetFileAttributesW(folder.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES ||
        !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
      throw std::runtime_error("Unsafe category folder.");
  }
  task.destination = std::filesystem::absolute(folder / parsed.filename).lexically_normal();
  task.expectedHash = hash;
  task.connections = static_cast<unsigned>(
                         SendMessageW(app->connections, CB_GETCURSEL, 0, 0)) +
                     1;
  task.limitBytesPerSecond =
      setting(app->bandwidth, 1048576,
              "Enter bandwidth in KiB/s (0 for unlimited).") *
      1024;
  auto delay = setting(app->schedule, 604800,
                       "Enter schedule delay in seconds from 0 to 604800.");
  if (std::filesystem::exists(task.destination))
    throw std::runtime_error(
        "A destination file already exists. Choose another folder.");
  for (const auto &item : app->items)
    if (CompareStringOrdinal(item.task.destination.c_str(), -1,
                             task.destination.c_str(), -1, TRUE) == CSTR_EQUAL)
      throw std::runtime_error("This destination is already in the queue.");
  if(app->items.size()>=1000)throw std::runtime_error("Remove completed entries before adding more than 1,000 jobs.");
  Item item;
  item.id = app->nextId++;
  item.task = std::move(task);
  item.category = category;
  item.notBefore =
      std::chrono::steady_clock::now() + std::chrono::seconds(delay);
  if (delay)
    item.status = L"Scheduled in " + std::to_wstring(delay) + L" seconds";
  item.events.push_back(item.status);
  app->items.push_back(std::move(item));
  SendMessageW(app->category,LB_SETCURSEL,0,0);
  SetWindowTextW(app->findTransfer,L"");
  rebuildQueue(app, app->items.size() - 1);
  persistQueueSoon(app);
  advance(app);
}
void add(App *app) {
  addTask(app, getText(app->url), trim(getText(app->hash)));
  SetWindowTextW(app->url, L"");
  SetWindowTextW(app->hash, L"");
}
void chooseFolder(App *app) {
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
          app->directory = path;
          SetWindowTextW(app->destination, path);
          CoTaskMemFree(path);
        }
        item->Release();
      }
    }
    dialog->Release();
  }
}
void remove(App *app, size_t index) {
  if (app->items[index].state == QueueState::Active)
    return;
  discardPartial(app->items[index].task);
  app->items.erase(app->items.begin() + index);
  (void)persistQueue(app);
  rebuildQueue(app, app->items.empty() ? std::optional<size_t>{}
                                       : std::optional<size_t>{std::min(
                                             index, app->items.size() - 1)});
}
void receiveUrl(App *app, std::wstring address) {
  address = trim(std::move(address));
  parseUrl(address);
  SetWindowTextW(app->url, address.c_str());
  report(app, L"URL detected. Review it and add to the queue.");
}
void pasteUrl(App *app) {
  if (!OpenClipboard(app->window))
    throw std::runtime_error("Clipboard is unavailable.");
  HANDLE handle = GetClipboardData(CF_UNICODETEXT);
  std::wstring value;
  if (handle) {
    auto pointer = static_cast<const wchar_t *>(GlobalLock(handle));
    if (pointer) {
      size_t count = GlobalSize(handle) / sizeof(wchar_t);
      auto end = std::find(pointer, pointer + count, L'\0');
      if (end - pointer <= 8192)
        value.assign(pointer, end);
      GlobalUnlock(handle);
    }
  }
  CloseClipboard();
  if (value.empty())
    throw std::runtime_error("Clipboard does not contain a supported URL.");
  receiveUrl(app, std::move(value));
}
class UrlDropTarget final : public IDropTarget {
  ULONG references_ = 1;
  HWND window_;
  CLIPFORMAT urlFormat_ = static_cast<CLIPFORMAT>(
      RegisterClipboardFormatW(L"UniformResourceLocatorW"));
  FORMATETC format(CLIPFORMAT type) {
    return {type, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
  }
  bool compatible(IDataObject *data) {
    auto url = format(urlFormat_), text = format(CF_UNICODETEXT);
    return SUCCEEDED(data->QueryGetData(&url)) ||
           SUCCEEDED(data->QueryGetData(&text));
  }

public:
  explicit UrlDropTarget(HWND window) : window_(window) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **value) override {
    if (!value)
      return E_POINTER;
    if (iid == IID_IUnknown || iid == IID_IDropTarget) {
      *value = static_cast<IDropTarget *>(this);
      AddRef();
      return S_OK;
    }
    *value = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
  ULONG STDMETHODCALLTYPE Release() override {
    auto remaining = --references_;
    if (!remaining)
      delete this;
    return remaining;
  }
  HRESULT STDMETHODCALLTYPE DragEnter(IDataObject *data, DWORD, POINTL,
                                      DWORD *effect) override {
    *effect = compatible(data) ? DROPEFFECT_COPY : DROPEFFECT_NONE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD *effect) override {
    *effect &= DROPEFFECT_COPY;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DragLeave() override { return S_OK; }
  HRESULT STDMETHODCALLTYPE Drop(IDataObject *data, DWORD, POINTL,
                                 DWORD *effect) override {
    *effect = DROPEFFECT_NONE;
    auto app =
        reinterpret_cast<App *>(GetWindowLongPtrW(window_, GWLP_USERDATA));
    if (!app)
      return S_OK;
    for (auto type : {urlFormat_, static_cast<CLIPFORMAT>(CF_UNICODETEXT)}) {
      auto spec = format(type);
      STGMEDIUM medium{};
      if (FAILED(data->GetData(&spec, &medium)))
        continue;
      std::wstring value;
      auto pointer = static_cast<const wchar_t *>(GlobalLock(medium.hGlobal));
      if (pointer) {
        auto size = GlobalSize(medium.hGlobal) / sizeof(wchar_t);
        auto end = std::find(pointer, pointer + size, L'\0');
        if (end - pointer <= 8192)
          value.assign(pointer, end);
        GlobalUnlock(medium.hGlobal);
      }
      ReleaseStgMedium(&medium);
      try {
        receiveUrl(app, std::move(value));
        *effect = DROPEFFECT_COPY;
        return S_OK;
      } catch (const std::exception &exception) {
        error(app, exception);
      }
    }
    return S_OK;
  }
};

std::filesystem::path listDialog(App *app, bool save) {
  wchar_t name[32768]{};
  OPENFILENAMEW dialog{sizeof(dialog)};
  dialog.hwndOwner = app->window;
  dialog.lpstrFilter = L"URL list (*.txt)\0*.txt\0";
  dialog.lpstrFile = name;
  dialog.nMaxFile = 32768;
  dialog.lpstrDefExt = L"txt";
  dialog.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST |
                 (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
  return (save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog))
             ? std::filesystem::path(name)
             : std::filesystem::path{};
}
void importUrls(App *app) {
  auto path = listDialog(app, false);
  if (path.empty())
    return;
  if (std::filesystem::file_size(path) > 1024 * 1024)
    throw std::runtime_error("URL list exceeds 1 MiB.");
  std::ifstream input(path, std::ios::binary);
  std::string raw{std::istreambuf_iterator<char>(input), {}};
  if (raw.starts_with("\xef\xbb\xbf"))
    raw.erase(0, 3);
  if (raw.empty())
    throw std::runtime_error("URL list is empty.");
  int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.data(),
                                   static_cast<int>(raw.size()), nullptr, 0);
  if (!length)
    throw std::runtime_error("Use a valid UTF-8 URL list.");
  std::wstring value(length, L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.data(),
                      static_cast<int>(raw.size()), value.data(), length);
  std::wistringstream lines(value);
  std::wstring line;
  size_t added = 0, rejected = 0;
  while (std::getline(lines, line)) {
    line = trim(std::move(line));
    if (line.empty())
      continue;
    try {
      addTask(app, line, {});
      ++added;
    } catch (...) {
      ++rejected;
    }
  }
  report(app, std::to_wstring(added) + L" URLs added. " +
                  std::to_wstring(rejected) +
                  L" invalid or duplicate URLs skipped.");
}
void exportUrls(App *app) {
  auto destination = listDialog(app, true);
  if (destination.empty())
    return;
  std::wstring values;
  for (const auto &item : app->items)
    values += item.task.url + L"\r\n";
  int size = WideCharToMultiByte(CP_UTF8, 0, values.data(),
                                 static_cast<int>(values.size()), nullptr, 0,
                                 nullptr, nullptr);
  std::string bytes(static_cast<size_t>(std::max(size, 0)), '\0');
  if (size)
    WideCharToMultiByte(CP_UTF8, 0, values.data(),
                        static_cast<int>(values.size()), bytes.data(), size,
                        nullptr, nullptr);
  auto temporary =
      destination.parent_path() /
      (L".phoneway-list-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
       std::to_wstring(GetTickCount64()) + L".tmp");
  HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr,
                            CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE)
    throw std::runtime_error("Unable to create URL list.");
  DWORD written = 0;
  bool ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()),
                      &written, nullptr) &&
            written == bytes.size() && FlushFileBuffers(file);
  CloseHandle(file);
  if (ok)
    ok = MoveFileExW(temporary.c_str(), destination.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
  if (!ok) {
    DeleteFileW(temporary.c_str());
    throw std::runtime_error("Unable to save URL list.");
  }
  report(app, L"URL list exported.");
}
void showHistory(App *app) {
  std::wstring content =
      L"Recent download history\n\nCompleted this session: " +
      std::to_wstring(app->sessionCompleted) + L"\nDelivered: " +
      sizeText(static_cast<double>(app->completedBytes)) + L"\n\n";
  size_t count = 0;
  for (auto it = app->completedHistory.rbegin();
       it != app->completedHistory.rend() && count < 30; ++it, ++count)
    content += *it + L"\n";
  MessageBoxW(app->window, content.c_str(), L"Download history",
              MB_OK | MB_ICONINFORMATION);
}
void showDetails(App *app, size_t index) {
  const auto &item = app->items[index];
  std::wstring content = item.task.destination.filename().wstring() +
                         L"\nCategory: " + item.category + L"\nTransferred: " +
                         sizeText(static_cast<double>(item.task.received)) +
                         L"\n";
  if (!item.task.actualHash.empty())
    content += L"SHA-256: " + item.task.actualHash + L"\n";
  content += L"\nTransfer log\n";
  for (const auto &event : item.events)
    content += event + L"\n";
  MessageBoxW(app->window, content.c_str(), L"Transfer details",
              MB_OK | MB_ICONINFORMATION);
}
void layout(App* app);
void applyColors(App* app);
void command(App *app, int id) {
  if(id==NewTransfer){SetFocus(app->url);return;}
  if(id==Options||id==Scheduler){
    app->expandedOptions=id==Scheduler?true:!app->expandedOptions;
    layout(app);
    SetFocus(id==Scheduler?app->schedule:(app->expandedOptions?app->hash:app->url));
    return;
  }
  if(id==PauseAll){
    app->queueHeld=true;
    for(auto& item:app->items){
      if(item.state==QueueState::Active)app->transfers.at(item.id)->action=Action::Pause;
      else if(item.state==QueueState::Queued){item.state=QueueState::Paused;item.restored=true;item.status=L"Paused in queue";item.events.push_back(item.status);}
    }
    rebuildQueue(app);persistQueueSoon(app);return;
  }
  if(id==ResumeAll){
    if(app->queueHeld&&!app->transfers.empty())return;
    app->queueHeld=false;
    auto now=std::chrono::steady_clock::now();
    for(auto& item:app->items)if(item.state==QueueState::Paused){
      item.state=QueueState::Queued;
      if(!item.restored||item.notBefore<=now){item.notBefore=now;item.status=L"Queued";}
      else item.status=L"Scheduled after resume";
      item.restored=false;item.events.push_back(L"Queue resume requested.");
    }
    rebuildQueue(app);persistQueueSoon(app);advance(app);return;
  }
  if(id==RemoveCompleted){
    std::erase_if(app->items,[](const Item& item){return item.state==QueueState::Completed;});
    rebuildQueue(app,app->items.size());persistQueueSoon(app);return;
  }

  if (id == Add) {
    add(app);
    return;
  }
  if (id == Folder) {
    chooseFolder(app);
    return;
  }
  if (id == Queue) {
    display(app);
    return;
  }
  if (id == ParallelLimit) {
    advance(app);
    return;
  }
  if (id == Category) {
    rebuildQueue(app);
    return;
  }
  if (id == PasteUrl) {
    pasteUrl(app);
    return;
  }
  if (id == ImportList) {
    importUrls(app);
    return;
  }
  if (id == ExportList) {
    exportUrls(app);
    return;
  }
  if (id == History) {
    showHistory(app);
    return;
  }
  if (id == Theme) {
    app->dark = !app->dark;
    SetWindowTextW(app->theme, app->dark ? L"Light" : L"Dark");
    applyColors(app);
    RedrawWindow(app->window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    return;
  }
  if (id == Help) {
    MessageBoxW(
        app->window,
        L"Phoneway Download Manager 1.5.0\n\nPaste or drop direct "
        L"HTTP/HTTPS URLs. Choose a folder. Use Options for "
        L"transfer settings, Scheduler for delay, and the sidebar to filter. "
        L"Pause all and Resume all control concurrent and queued jobs. "
        L"Clear complete removes session entries while keeping files. Set "
        L"optional SHA-256, schedule delay and bandwidth limit. "
        L"Category folders are optional. Downloads "
        L"run concurrently up to the selected limit. Keep the application open "
        L"for scheduled transfers. Resume "
        L"uses validated HTTP Range when supported; otherwise it "
        L"restarts safely. Multiple connections use validated bounded ranges "
        L"when available. Segmented pauses restart; bandwidth-capped transfers "
        L"use one connection. The URL list "
        L"imports/exports URLs only. Unfinished jobs are stored in the Windows-user protected queue and reopen paused. Resume restores any remaining scheduled delay.\n\nPHONEWAY TECHNICAL INSTITUTE",
        L"Help and About", MB_OK | MB_ICONINFORMATION);
    return;
  }
  auto index = selection(app);
  if (!index)
    return;
  auto &item = app->items[*index];
  if (id == Details) {
    showDetails(app, *index);
    return;
  }
  switch (id) {
  case Pause:
    if (item.state == QueueState::Active) {
      app->transfers.at(item.id)->action = Action::Pause;
      report(app, L"Pause requested…");
    }
    break;
  case Resume:
    if (item.state == QueueState::Paused || item.state == QueueState::Failed ||
        item.state == QueueState::Cancelled) {
      app->queueHeld=false;
      item.state = QueueState::Queued;
      auto now=std::chrono::steady_clock::now();
      if(!item.restored||item.notBefore<=now){item.status=L"Queued";item.notBefore=now;}
      else item.status=L"Scheduled after restore.";
      item.restored=false;
      item.events.push_back(L"Retry or resume requested.");
      persistQueueSoon(app);
      updateRow(app, *index);
      advance(app);
    }
    break;
  case Cancel:
    if (item.state == QueueState::Active) {
      app->transfers.at(item.id)->action = Action::Cancel;
      report(app, L"Cancellation requested…");
    } else if (item.state != QueueState::Completed) {
      discardPartial(item.task);
      item.state = QueueState::Cancelled;
      item.status = L"Cancelled";
      item.progress = {};
      persistQueueSoon(app);
      updateRow(app, *index);
    }
    break;
  case Remove:
    remove(app, *index);
    break;
  case OpenLink:
    if (item.state == QueueState::Completed && std::filesystem::exists(item.task.destination))
      ShellExecuteW(app->window, L"open", item.task.destination.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    else
      ShellExecuteW(app->window, L"open", item.task.url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    break;
  }
}
LRESULT CALLBACK checkboxProc(HWND window,UINT message,WPARAM wparam,LPARAM lparam,UINT_PTR id,DWORD_PTR context) {
  auto* app=reinterpret_cast<App*>(context);
  if(message==WM_ERASEBKGND)return 1;
  if(message==WM_PAINT||message==WM_PRINTCLIENT){
    PAINTSTRUCT paint{};
    HDC dc=message==WM_PAINT?BeginPaint(window,&paint):reinterpret_cast<HDC>(wparam);
    RECT area{};GetClientRect(window,&area);
    HBRUSH background=CreateSolidBrush(app->dark?RGB(18,30,43):RGB(255,255,255));
    FillRect(dc,&area,background);DeleteObject(background);
    bool checked=SendMessageW(window,BM_GETCHECK,0,0)==BST_CHECKED;
    const int dpi=GetDpiForWindow(window);
    const int size=MulDiv(16,dpi,96),y=(area.bottom-size)/2;
    HBRUSH box=CreateSolidBrush(checked?RGB(180,88,18):(app->dark?RGB(33,49,64):RGB(247,249,252)));
    HPEN border=CreatePen(PS_SOLID,1,app->dark?RGB(155,174,193):RGB(109,127,145));
    auto oldBrush=SelectObject(dc,box),oldPen=SelectObject(dc,border);
    RoundRect(dc,1,y,1+size,y+size,MulDiv(4,dpi,96),MulDiv(4,dpi,96));
    SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(box);DeleteObject(border);
    if(checked){
      HPEN tick=CreatePen(PS_SOLID,MulDiv(2,dpi,96),RGB(255,255,255));auto prior=SelectObject(dc,tick);
      MoveToEx(dc,MulDiv(4,dpi,96),y+size/2,nullptr);LineTo(dc,size/2,y+3*size/4);LineTo(dc,MulDiv(14,dpi,96),y+size/4);
      SelectObject(dc,prior);DeleteObject(tick);
    }
    RECT text=area;text.left=MulDiv(22,dpi,96);
    auto font=reinterpret_cast<HFONT>(SendMessageW(window,WM_GETFONT,0,0));auto previous=SelectObject(dc,font);
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,app->dark?RGB(238,245,250):RGB(26,44,62));
    auto label=getText(window);DrawTextW(dc,label.c_str(),-1,&text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
    SelectObject(dc,previous);
    if(GetFocus()==window)DrawFocusRect(dc,&text);
    if(message==WM_PAINT)EndPaint(window,&paint);
    return 0;
  }
  if(message==WM_NCDESTROY)RemoveWindowSubclass(window,checkboxProc,id);
  auto result=DefSubclassProc(window,message,wparam,lparam);
  if(message==WM_LBUTTONUP||message==WM_KEYUP||message==BM_SETCHECK||message==WM_SETFOCUS||message==WM_KILLFOCUS)
    InvalidateRect(window,nullptr,FALSE);
  return result;
}

HWND control(App *app, const wchar_t *type, const wchar_t *text, DWORD style,
             int id = 0, DWORD ex = 0) {
  HWND hwnd = CreateWindowExW(
      ex, type, text,
      WS_CHILD | WS_VISIBLE | phoneway_ui::styledButton(type, style), 0, 0, 0,
      0, app->window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
      GetModuleHandleW(nullptr), nullptr);
  SendMessageW(hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(app->body), TRUE);
  return hwnd;
}
COLORREF baseColor(const App* app){return app->dark?RGB(18,30,43):RGB(245,247,250);}
COLORREF tableColor(const App* app){return app->dark?RGB(24,38,51):RGB(255,255,255);}
COLORREF primaryText(const App* app){return app->dark?RGB(236,241,247):RGB(30,48,64);}
constexpr std::array<COLORREF,7> typeColors{RGB(233,161,68),RGB(109,173,233),RGB(175,135,229),RGB(230,122,102),RGB(81,195,177),RGB(105,163,224),RGB(163,181,201)};
void applyColors(App* app){
  ListView_SetBkColor(app->queue,tableColor(app));ListView_SetTextBkColor(app->queue,tableColor(app));
  ListView_SetTextColor(app->queue,primaryText(app));
  SendMessageW(app->meter,PBM_SETBARCOLOR,0,RGB(232,148,47));
  InvalidateRect(ListView_GetHeader(app->queue),nullptr,FALSE);
}
HIMAGELIST createFileIcons(HWND window,int dpi){
  int size=MulDiv(19,dpi,96);
  HIMAGELIST images=ImageList_Create(size,size,ILC_COLOR32|ILC_MASK,7,0);
  if(!images)return nullptr;
  HDC screen=GetDC(window),dc=CreateCompatibleDC(screen);
  for(auto color:typeColors){
    HBITMAP bitmap=CreateCompatibleBitmap(screen,size,size);auto old=SelectObject(dc,bitmap);
    RECT area{0,0,size,size};HBRUSH mask=CreateSolidBrush(RGB(255,0,255));FillRect(dc,&area,mask);DeleteObject(mask);
    int m=std::max(1,size/7);POINT document[]={{m,m},{size*2/3,m},{size-m,size/3},{size-m,size-m},{m,size-m}};
    HPEN pen=CreatePen(PS_SOLID,1,color);HBRUSH brush=CreateSolidBrush(color);
    auto oldPen=SelectObject(dc,pen),oldBrush=SelectObject(dc,brush);Polygon(dc,document,5);
    SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(pen);DeleteObject(brush);
    HPEN detail=CreatePen(PS_SOLID,std::max(1,size/15),RGB(255,255,255));oldPen=SelectObject(dc,detail);
    MoveToEx(dc,size/3,size/2,nullptr);LineTo(dc,2*size/3,size/2);MoveToEx(dc,size/3,2*size/3,nullptr);LineTo(dc,2*size/3,2*size/3);
    SelectObject(dc,oldPen);DeleteObject(detail);SelectObject(dc,old);ImageList_AddMasked(images,bitmap,RGB(255,0,255));DeleteObject(bitmap);
  }
  DeleteDC(dc);ReleaseDC(window,screen);return images;
}
void drawToolbar(App* app,const DRAWITEMSTRUCT& item){
  using namespace Gdiplus;
  Graphics graphics(item.hDC);graphics.SetSmoothingMode(SmoothingModeAntiAlias);
  auto b=baseColor(app);graphics.Clear(Color(255,GetRValue(b),GetGValue(b),GetBValue(b)));
  float w=static_cast<float>(item.rcItem.right),h=static_cast<float>(item.rcItem.bottom);
  float dpi=static_cast<float>(GetDpiForWindow(item.hwndItem))/96;
  bool disabled=(item.itemState&ODS_DISABLED)!=0,pressed=(item.itemState&ODS_SELECTED)!=0;
  bool selected=item.CtlID==Options&&app->expandedOptions;
  Color fill=app->dark?Color(255,33,49,64):Color(255,232,238,246);
  if(item.CtlID==NewTransfer)fill=app->dark?Color(255,92,53,20):Color(255,255,231,196);
  if(pressed||selected)fill=Color(255,84,104,124);
  SolidBrush panel(fill);
  GraphicsPath shape;float r=7*dpi,d=2*r;
  shape.AddArc(2.0f,2.0f,d,d,180,90);shape.AddArc(w-2-d,2.0f,d,d,270,90);
  shape.AddArc(w-2-d,h-2-d,d,d,0,90);shape.AddArc(2.0f,h-2-d,d,d,90,90);shape.CloseFigure();graphics.FillPath(&panel,&shape);
  COLORREF base=primaryText(app);
  Color ink=disabled?Color(255,112,124,137):Color(255,GetRValue(base),GetGValue(base),GetBValue(base));
  Color accent=disabled?ink:Color(255,238,163,74);
  if(!app->dark&&!disabled)accent=Color(255,151,76,15);
  auto state=graphics.Save();float scale=std::min(w/52,h/62);
  graphics.TranslateTransform(w/2,h*.39f);graphics.ScaleTransform(scale,scale);
  Gdiplus::Pen pen(accent,2.2f);pen.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
  auto line=[&](float x,float y,float a,float b){graphics.DrawLine(&pen,x,y,a,b);};
  auto rect=[&](float x,float y,float a,float b){graphics.DrawRectangle(&pen,x,y,a,b);};
  switch(item.CtlID){
    case NewTransfer:line(-11,0,11,0);line(0,-11,0,11);break;
    case Resume:line(-7,-10,9,0);line(9,0,-7,10);line(-7,10,-7,-10);break;
    case Pause:line(-4,-9,-4,9);line(4,-9,4,9);break;
    case PauseAll:rect(-12,-8,18,18);line(-6,-4,-6,6);line(0,-4,0,6);line(-7,-12,11,-12);line(11,-12,11,5);break;
    case ResumeAll:rect(-12,-8,18,18);line(-7,-4,2,1);line(2,1,-7,6);line(-7,6,-7,-4);line(-7,-12,11,-12);line(11,-12,11,5);break;
    case Cancel:rect(-8,-8,16,16);line(-4,-4,4,4);line(-4,4,4,-4);break;
    case Remove:line(-10,-7,10,-7);line(-5,-11,5,-11);rect(-7,-5,14,16);line(-2,-2,-2,7);line(2,-2,2,7);break;
    case RemoveCompleted:rect(-10,-10,20,20);line(-5,0,-1,5);line(-1,5,7,-5);break;
    case Options:for(float y:{-8.0f,0.0f,8.0f})line(-11,y,11,y);graphics.DrawEllipse(&pen,-6.0f,-11.0f,6.0f,6.0f);graphics.DrawEllipse(&pen,1.0f,-3.0f,6.0f,6.0f);graphics.DrawEllipse(&pen,-5.0f,5.0f,6.0f,6.0f);break;
    case Scheduler:graphics.DrawEllipse(&pen,-11.0f,-11.0f,22.0f,22.0f);line(0,-6,0,0);line(0,0,6,3);break;
    case History:graphics.DrawArc(&pen,-10.0f,-10.0f,20.0f,20.0f,220.0f,300.0f);line(-10,-8,-10,0);line(-10,0,-3,0);line(0,-5,0,0);line(0,0,5,3);break;
    case Details:rect(-9,-11,18,22);line(-4,-5,4,-5);line(-4,0,4,0);line(-4,5,2,5);break;
    default:line(-10,0,10,0);break;
  }
  graphics.Restore(state);
  FontFamily family(L"Segoe UI");Font font(&family,std::max(9.0f,std::min(12.0f*dpi,w/8)),FontStyleRegular,UnitPixel);
  StringFormat format;format.SetAlignment(StringAlignmentCenter);format.SetLineAlignment(StringAlignmentCenter);format.SetTrimming(StringTrimmingEllipsisCharacter);format.SetFormatFlags(StringFormatFlagsNoWrap);
  SolidBrush label(ink);auto text=getText(item.hwndItem);graphics.DrawString(text.c_str(),-1,&font,RectF(2,h*.65f,w-4,h*.30f),&format,&label);
  if(item.itemState&ODS_FOCUS){RECT focus=item.rcItem;InflateRect(&focus,-5,-5);DrawFocusRect(item.hDC,&focus);}
}
void drawCategory(App* app,const DRAWITEMSTRUCT& item){
  if(item.itemID>=categoryLabels.size())return;
  auto rect=item.rcItem;bool chosen=(item.itemState&ODS_SELECTED)!=0;
  COLORREF background=chosen?(app->dark?RGB(56,73,89):RGB(216,229,243)):tableColor(app);
  HBRUSH brush=CreateSolidBrush(background);FillRect(item.hDC,&rect,brush);DeleteObject(brush);
  int dpi=GetDpiForWindow(app->window),margin=MulDiv(10,dpi,96);
  if(chosen){RECT mark=rect;mark.right=mark.left+MulDiv(3,dpi,96);brush=CreateSolidBrush(RGB(231,154,65));FillRect(item.hDC,&mark,brush);DeleteObject(brush);}
  COLORREF icon=item.itemID>=categoryStart?typeColors[item.itemID-categoryStart]:RGB(229,157,69);
  int x=rect.left+margin*(item.itemID>=categoryStart?2:1), y=(rect.top+rect.bottom)/2, k=MulDiv(8,dpi,96);
  brush=CreateSolidBrush(icon);HPEN pen=CreatePen(PS_SOLID,1,icon);auto oldBrush=SelectObject(item.hDC,brush),oldPen=SelectObject(item.hDC,pen);
  if(item.itemID>=categoryStart){RoundRect(item.hDC,x,y-k,x+2*k,y+k,3,3);}
  else {RECT tab{x,y-k,x+k,y-k/2};FillRect(item.hDC,&tab,brush);RoundRect(item.hDC,x,y-k/2,x+2*k,y+k,3,3);}
  SelectObject(item.hDC,oldBrush);SelectObject(item.hDC,oldPen);DeleteObject(brush);DeleteObject(pen);
  int count=item.itemID<app->categoryCounts.size()?app->categoryCounts[item.itemID]:0;
  rect.left=x+2*k+margin;rect.right-=margin;
  SetBkMode(item.hDC,TRANSPARENT);SetTextColor(item.hDC,primaryText(app));auto oldFont=SelectObject(item.hDC,app->body);
  auto number=std::to_wstring(count);RECT countRect=rect;countRect.left=std::max(rect.left,rect.right-MulDiv(31,dpi,96));
  DrawTextW(item.hDC,number.c_str(),-1,&countRect,DT_RIGHT|DT_SINGLELINE|DT_VCENTER);
  rect.right=countRect.left-3;
  DrawTextW(item.hDC,categoryLabels[item.itemID],-1,&rect,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
  SelectObject(item.hDC,oldFont);
}
LRESULT CALLBACK headerProc(HWND window,UINT message,WPARAM wparam,LPARAM lparam,UINT_PTR id,DWORD_PTR data){
  auto* app=reinterpret_cast<App*>(data);
  if(message==WM_PAINT||message==WM_PRINTCLIENT){
    PAINTSTRUCT paint{};HDC dc=message==WM_PAINT?BeginPaint(window,&paint):reinterpret_cast<HDC>(wparam);
    RECT area{};GetClientRect(window,&area);auto heading=app->dark?RGB(32,47,62):RGB(226,234,243);
    HBRUSH brush=CreateSolidBrush(heading);FillRect(dc,&area,brush);DeleteObject(brush);
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,primaryText(app));auto oldFont=SelectObject(dc,app->body);
    for(int i=0;i<Header_GetItemCount(window);++i){
      RECT rect{};Header_GetItemRect(window,i,&rect);rect.left+=8;rect.right-=5;
      if(i<static_cast<int>(columnLabels.size())){
        auto text=std::wstring(columnLabels[i]);
        if(i==app->sortColumn)text+=app->sortAscending?L"  ▲":L"  ▼";
        DrawTextW(dc,text.c_str(),-1,&rect,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
      }
      HPEN line=CreatePen(PS_SOLID,1,app->dark?RGB(67,84,101):RGB(168,185,201));auto oldPen=SelectObject(dc,line);
      MoveToEx(dc,rect.right+4,rect.top+2,nullptr);LineTo(dc,rect.right+4,rect.bottom-2);SelectObject(dc,oldPen);DeleteObject(line);
    }
    SelectObject(dc,oldFont);if(message==WM_PAINT)EndPaint(window,&paint);return 0;
  }
  if(message==WM_ERASEBKGND)return 1;
  if(message==WM_NCDESTROY)RemoveWindowSubclass(window,headerProc,id);
  return DefSubclassProc(window,message,wparam,lparam);
}
void layout(App *app) {
  RECT rect{};GetClientRect(app->window,&rect);
  if(rect.right<=0||rect.bottom<=0)return;
  int dpi=GetDpiForWindow(app->window);
  int w=MulDiv(rect.right,96,dpi),h=MulDiv(rect.bottom,96,dpi);
  auto move=[dpi](HWND hwnd,int x,int y,int width,int height){
    MoveWindow(hwnd,MulDiv(x,dpi,96),MulDiv(y,dpi,96),std::max(1,MulDiv(width,dpi,96)),std::max(1,MulDiv(height,dpi,96)),TRUE);
  };
  move(app->brand,24,9,390,20);move(app->heading,24,30,410,32);
  move(app->importList,w-432,24,105,32);move(app->exportList,w-319,24,105,32);
  move(app->theme,w-206,24,92,32);move(app->help,w-106,24,90,32);
  std::array<HWND,12> toolbar{app->newTransfer,app->resume,app->pause,app->pauseAll,app->resumeAll,app->cancel,app->remove,app->removeCompleted,app->options,app->scheduler,app->history,app->details};
  int gap=5,unit=(w-48-11*gap)/12;
  for(int i=0;i<static_cast<int>(toolbar.size());++i)move(toolbar[i],24+i*(unit+gap),79,unit,65);
  move(app->urlLabel,24,157,100,27);move(app->url,126,154,w-382,32);
  move(app->paste,w-249,154,102,32);move(app->add,w-140,154,116,32);
  move(app->destination,24,194,w-184,31);move(app->folder,w-152,194,128,31);
  for(auto control:{app->hashLabel,app->hash,app->scheduleLabel,app->schedule,app->bandwidthLabel,app->bandwidth,
        app->categoryFolders,app->sound,app->parallelLabel,app->parallel,app->connectionLabel,app->connections})
    ShowWindow(control,app->expandedOptions?SW_SHOWNA:SW_HIDE);
  int top=237;
  if(app->expandedOptions){
    move(app->hashLabel,24,237,145,26);move(app->hash,174,234,w-198,31);
    move(app->scheduleLabel,24,276,146,25);move(app->schedule,170,272,70,31);
    move(app->bandwidthLabel,249,276,174,25);move(app->bandwidth,426,272,78,31);
    move(app->categoryFolders,516,272,163,31);move(app->sound,687,272,160,31);
    move(app->parallelLabel,24,315,90,25);move(app->parallel,118,311,62,180);
    move(app->connectionLabel,197,315,112,25);move(app->connections,315,311,60,180);
    top=350;
  }
  int sidebar=208,left=24+sidebar+12;
  move(app->sidebarTitle,24,top,sidebar,27);move(app->listTitle,left,top,w-left-300,27);
  move(app->findTransfer,w-284,top-3,260,30);
  int listTop=top+32,listHeight=std::max(1,h-listTop-84);
  move(app->category,24,listTop,sidebar,listHeight);move(app->queue,left,listTop,w-left-24,listHeight);
  int tableWidth=MulDiv(w-left-24,dpi,96);
  if(app->tableWidth!=tableWidth){
    app->tableWidth=tableWidth;
    std::array<int,7> widths{std::max(200,w-left-24-635),91,155,89,92,105,103};
    for(int col=0;col<static_cast<int>(widths.size());++col)ListView_SetColumnWidth(app->queue,col,MulDiv(widths[col],dpi,96));
  }
  move(app->meter,24,h-76,w-48,10);
  move(app->summary,24,h-58,w-182,26);move(app->open,w-152,h-63,128,30);
  move(app->status,24,h-30,w-48,25);
}
void updateFonts(App* app,UINT dpi){
  auto priorBody=app->body,priorTitle=app->title;
  app->dpi=dpi;
  app->body=CreateFontW(-MulDiv(16,dpi,96),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
  app->title=CreateFontW(-MulDiv(25,dpi,96),0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
  for(HWND child=GetWindow(app->window,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))
    SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(child==app->heading?app->title:app->body),TRUE);
  if(priorBody)DeleteObject(priorBody);if(priorTitle)DeleteObject(priorTitle);
  if(app->queue){
    auto newIcons=createFileIcons(app->window,dpi);
    if(newIcons){ListView_SetImageList(app->queue,newIcons,LVSIL_SMALL);if(app->fileIcons)ImageList_Destroy(app->fileIcons);app->fileIcons=newIcons;}
    SendMessageW(ListView_GetHeader(app->queue),WM_SETFONT,reinterpret_cast<WPARAM>(app->body),TRUE);
  }
  if(app->category)SendMessageW(app->category,LB_SETITEMHEIGHT,0,MulDiv(30,dpi,96));
}
LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
  auto app = reinterpret_cast<App *>(GetWindowLongPtrW(window, GWLP_USERDATA));
  try {
    switch (message) {
    case WM_CREATE: {
      app = new App{};
      app->window = window;
      SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
      updateFonts(app,GetDpiForWindow(window));
      app->brand = control(app, L"STATIC", L"PHONEWAY TECHNICAL INSTITUTE", 0);
      app->heading = control(app, L"STATIC", L"Download Manager", 0);
      SendMessageW(app->heading, WM_SETFONT,
                   reinterpret_cast<WPARAM>(app->title), TRUE);
      auto button = [&](int id, const wchar_t *label) {
        return control(app, L"BUTTON", label, WS_TABSTOP, id);
      };
      app->urlLabel = control(app, L"STATIC", L"File URL", 0);
      app->url = control(app, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL,
                         UrlInput, WS_EX_CLIENTEDGE);
      SendMessageW(app->url, EM_SETLIMITTEXT, 8192, 0);
      app->hashLabel = control(app, L"STATIC", L"SHA-256 (optional)", 0);
      app->hash = control(app, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL,
                          HashInput, WS_EX_CLIENTEDGE);
      SendMessageW(app->hash, EM_SETLIMITTEXT, 64, 0);
      app->destination =
          control(app, L"EDIT", L"Choose a download folder",
                  ES_READONLY | ES_AUTOHSCROLL, Destination, WS_EX_CLIENTEDGE);
      app->folder = button(Folder, L"Folder…");
      app->add = button(Add, L"Add URL");
      app->paste = button(PasteUrl, L"Paste URL");
      app->scheduleLabel = control(app, L"STATIC", L"Start after (sec)", 0);
      app->schedule = control(app, L"EDIT", L"0", WS_TABSTOP | ES_NUMBER,
                              Schedule, WS_EX_CLIENTEDGE);
      app->bandwidthLabel = control(app, L"STATIC", L"KiB/s (0=unlimited)", 0);
      app->bandwidth = control(app, L"EDIT", L"0", WS_TABSTOP | ES_NUMBER,
                               Bandwidth, WS_EX_CLIENTEDGE);
      app->categoryFolders =
          control(app, L"BUTTON", L"Category folders",
                  WS_TABSTOP | BS_AUTOCHECKBOX, CategoryFolders);
      app->sound = control(app, L"BUTTON", L"Completion sound",
                           WS_TABSTOP | BS_AUTOCHECKBOX, Sound);
      SetWindowSubclass(app->categoryFolders,checkboxProc,1,reinterpret_cast<DWORD_PTR>(app));
      SetWindowSubclass(app->sound,checkboxProc,1,reinterpret_cast<DWORD_PTR>(app));
      app->category=control(app,L"LISTBOX",L"",WS_TABSTOP|LBS_NOTIFY|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|LBS_NOINTEGRALHEIGHT|WS_VSCROLL,Category);
      SendMessageW(app->category,LB_SETITEMHEIGHT,0,MulDiv(30,app->dpi,96));
      for(auto group:categoryLabels)SendMessageW(app->category,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(group));
      SendMessageW(app->category,LB_SETCURSEL,0,0);
      app->parallelLabel = control(app, L"STATIC", L"Parallel", 0);
      app->parallel = control(app, L"COMBOBOX", L"",
                              WS_TABSTOP | CBS_DROPDOWNLIST, ParallelLimit);
      for (const auto *value : {L"1", L"2", L"3", L"4"})
        SendMessageW(app->parallel, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(value));
      SendMessageW(app->parallel, CB_SETCURSEL, 0, 0);
      app->connectionLabel = control(app, L"STATIC", L"Connections", 0);
      app->connections = control(app, L"COMBOBOX", L"",
                                 WS_TABSTOP | CBS_DROPDOWNLIST, Connections);
      for (const auto *value : {L"1", L"2", L"3", L"4"})
        SendMessageW(app->connections, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(value));
      SendMessageW(app->connections, CB_SETCURSEL, 0, 0);
      app->summary = control(app, L"STATIC", L"", 0, Summary);
      wchar_t customHistory[32768]{};
      DWORD length=GetEnvironmentVariableW(L"PHONEWAY_DM_HISTORY_FILE",customHistory,32768);
      if(length&&length<32768)app->historyPath=customHistory;
      else{
        PWSTR directory=nullptr;
        if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData,KF_FLAG_DEFAULT,nullptr,&directory))){
          app->historyPath=std::filesystem::path(directory)/L"Phoneway"/L"DownloadManager"/L"history.pth";
          CoTaskMemFree(directory);
        }
      }
      wchar_t customQueue[32768]{};
      DWORD queueLength=GetEnvironmentVariableW(L"PHONEWAY_DM_QUEUE_FILE",customQueue,32768);
      if(queueLength&&queueLength<32768)app->queuePath=customQueue;
      else if(!app->historyPath.empty()){app->queuePath=app->historyPath;app->queuePath.replace_extension(L".pdq");}
      if(!app->historyPath.empty()){
        try{app->completedHistory=phoneway_history::loadHistory(app->historyPath);}
        catch(const std::exception&){app->historyPath.clear();}
      }
      app->queue=control(app,WC_LISTVIEWW,L"",WS_TABSTOP|LVS_REPORT|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_SHAREIMAGELISTS|WS_VSCROLL|WS_HSCROLL,Queue);
      ListView_SetExtendedListViewStyle(app->queue,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_INFOTIP|LVS_EX_LABELTIP);
      for(int col=0;col<static_cast<int>(columnLabels.size());++col){
        LVCOLUMNW definition{};definition.mask=LVCF_TEXT|LVCF_WIDTH|LVCF_FMT;
        definition.pszText=const_cast<LPWSTR>(columnLabels[col]);definition.cx=100;
        definition.fmt=LVCFMT_LEFT;ListView_InsertColumn(app->queue,col,&definition);
      }
      app->fileIcons=createFileIcons(window,app->dpi);
      if(app->fileIcons)ListView_SetImageList(app->queue,app->fileIcons,LVSIL_SMALL);
      SetWindowSubclass(ListView_GetHeader(app->queue),headerProc,1,reinterpret_cast<DWORD_PTR>(app));
      app->pause = button(Pause, L"Pause");
      app->resume = button(Resume, L"Resume / retry");
      app->cancel = button(Cancel, L"Cancel");
      app->remove = button(Remove, L"Remove");
      app->open = button(OpenLink, L"Open");
      app->details = button(Details, L"Details");
      app->importList = button(ImportList, L"Import list");
      app->exportList = button(ExportList, L"Export list");
      app->history = button(History, L"History");
      app->theme = button(Theme, L"Light");
      app->newTransfer=button(NewTransfer,L"New transfer");
      app->pauseAll=button(PauseAll,L"Pause all");
      app->resumeAll=button(ResumeAll,L"Resume all");
      app->removeCompleted=button(RemoveCompleted,L"Clear complete");
      app->options=button(Options,L"Options");
      app->scheduler=button(Scheduler,L"Scheduler");
      app->sidebarTitle=control(app,L"STATIC",L"TRANSFER LIBRARY",0,SidebarTitle);
      app->findTransfer=control(app,L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL|WS_BORDER,FindTransfer);
      SendMessageW(app->findTransfer,EM_SETLIMITTEXT,256,0);
      SendMessageW(app->findTransfer,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"File name, ext:zip or category:Video"));
      app->listTitle=control(app,L"STATIC",L"All transfers",0,ListTitle);
      app->help = button(Help, L"Help");
      app->meter = control(app, PROGRESS_CLASSW, L"", PBS_SMOOTH, Meter);
      SendMessageW(app->meter, PBM_SETRANGE32, 0, 1000);
      app->status = control(app, L"STATIC", L"", 0, Status);
      applyColors(app);
      layout(app);
      display(app);
      restoreQueue(app);
      SetTimer(window, 1, 1000, nullptr);
      auto target = new UrlDropTarget(window);
      RegisterDragDrop(window, target);
      target->Release();
      return 0;
    }
    case WM_DPICHANGED:
      if(app){
        updateFonts(app,HIWORD(wparam));app->tableWidth=0;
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
        FillRect(dc, &r,
                 app->dark ? app->darkBrush : GetSysColorBrush(COLOR_WINDOW));
        r.bottom = MulDiv(69,app->dpi,96);
        FillRect(dc, &r, app->headerBrush);
        r.top = MulDiv(66,app->dpi,96);
        r.bottom = MulDiv(69,app->dpi,96);
        HBRUSH highlight = CreateSolidBrush(RGB(233, 150, 54));
        FillRect(dc, &r, highlight);
        DeleteObject(highlight);
        return 1;
      }

      break;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
      if (app && app->dark) {
        HDC dc = reinterpret_cast<HDC>(wparam);
        SetBkColor(dc, RGB(33, 49, 64));
        SetTextColor(dc, RGB(245, 250, 255));
        return reinterpret_cast<LRESULT>(app->darkInput);
      }
      break;
    case WM_DRAWITEM:
      if(app&&wparam==Category){drawCategory(app,*reinterpret_cast<DRAWITEMSTRUCT*>(lparam));return TRUE;}
      if(app&&reinterpret_cast<DRAWITEMSTRUCT*>(lparam)->CtlType==ODT_BUTTON){
        const auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
        switch(item.CtlID){
          case NewTransfer:case Pause:case Resume:case PauseAll:case ResumeAll:case Cancel:case Remove:case RemoveCompleted:case Options:case Scheduler:case History:case Details:
            drawToolbar(app,item);break;
          default:phoneway_ui::drawButton(item,RGB(180,88,18),app->dark||item.CtlID==Theme||item.CtlID==Help||item.CtlID==ImportList||item.CtlID==ExportList,item.CtlID==Add);break;
        }
        return TRUE;
      }
      break;
    case WM_NOTIFY:
      if(app){
        const auto* header=reinterpret_cast<const NMHDR*>(lparam);
        if(header->hwndFrom==app->queue){
          if(header->code==LVN_ITEMCHANGED&&!app->rebuilding){display(app);return 0;}
          if(header->code==LVN_COLUMNCLICK){
            int col=reinterpret_cast<const NMLISTVIEW*>(lparam)->iSubItem;
            if(col==app->sortColumn)app->sortAscending=!app->sortAscending;
            else {app->sortColumn=col;app->sortAscending=true;}
            rebuildQueue(app);InvalidateRect(ListView_GetHeader(app->queue),nullptr,FALSE);return 0;
          }
          if(header->code==NM_DBLCLK){if(auto item=selection(app))showDetails(app,*item);return 0;}
          if(header->code==NM_CUSTOMDRAW){
            auto* draw=reinterpret_cast<NMLVCUSTOMDRAW*>(lparam);
            if(draw->nmcd.dwDrawStage==CDDS_PREPAINT)return CDRF_NOTIFYITEMDRAW;
            if(draw->nmcd.dwDrawStage==CDDS_ITEMPREPAINT)return CDRF_NOTIFYSUBITEMDRAW;
            if(draw->nmcd.dwDrawStage==(CDDS_ITEMPREPAINT|CDDS_SUBITEM)){
              size_t row=draw->nmcd.dwItemSpec;
              if(row>=app->visible.size())return CDRF_DODEFAULT;
              const auto& item=app->items[app->visible[row]];
              RECT cell{};
              if(!ListView_GetSubItemRect(app->queue,static_cast<int>(row),draw->iSubItem,LVIR_BOUNDS,&cell))return CDRF_DODEFAULT;
              if(draw->iSubItem==0)cell.right=cell.left+ListView_GetColumnWidth(app->queue,0);
              bool selected=(ListView_GetItemState(app->queue,static_cast<int>(row),LVIS_SELECTED)&LVIS_SELECTED)!=0;
              COLORREF background=selected?(app->dark?RGB(51,78,99):RGB(212,229,246)):
                  app->dark?(row%2?RGB(29,44,58):RGB(24,38,51)):(row%2?RGB(238,244,249):RGB(255,255,255));
              COLORREF ink=primaryText(app);
              HBRUSH brush=CreateSolidBrush(background);FillRect(draw->nmcd.hdc,&cell,brush);DeleteObject(brush);
              const int margin=MulDiv(5,app->dpi,96);
              RECT text=cell;text.left+=margin;text.right-=margin;
              if(draw->iSubItem==0&&app->fileIcons){
                int iconWidth=0,iconHeight=0;ImageList_GetIconSize(app->fileIcons,&iconWidth,&iconHeight);
                ImageList_Draw(app->fileIcons,iconFor(item),draw->nmcd.hdc,text.left,cell.top+(cell.bottom-cell.top-iconHeight)/2,ILD_TRANSPARENT);
                text.left+=iconWidth+margin;
              }
              if(draw->iSubItem==2){
                if(item.state==QueueState::Completed)ink=app->dark?RGB(94,215,162):RGB(14,116,72);
                else if(item.state==QueueState::Failed||item.state==QueueState::Cancelled)ink=app->dark?RGB(248,141,148):RGB(166,38,50);
                else if(item.state==QueueState::Paused)ink=app->dark?RGB(242,184,96):RGB(145,80,12);
                else if(item.state==QueueState::Active){
                  ink=app->dark?RGB(112,201,250):RGB(15,92,145);
                  if(item.progress.knownTotal&&item.progress.total){
                    double ratio=std::min(1.0,static_cast<double>(item.progress.received)/item.progress.total);
                    RECT track{text.left,cell.bottom-MulDiv(3,app->dpi,96),text.right,cell.bottom-MulDiv(1,app->dpi,96)};
                    HBRUSH trackBrush=CreateSolidBrush(app->dark?RGB(71,92,108):RGB(194,210,224));
                    FillRect(draw->nmcd.hdc,&track,trackBrush);DeleteObject(trackBrush);
                    track.right=track.left+static_cast<LONG>((track.right-track.left)*ratio);
                    trackBrush=CreateSolidBrush(RGB(232,156,54));FillRect(draw->nmcd.hdc,&track,trackBrush);DeleteObject(trackBrush);
                    text.bottom=track.top;
                  }
                }
              }
              auto values=rowCells(item);auto label=values[draw->iSubItem];
              auto font=SelectObject(draw->nmcd.hdc,app->body);SetBkMode(draw->nmcd.hdc,TRANSPARENT);SetTextColor(draw->nmcd.hdc,ink);
              DrawTextW(draw->nmcd.hdc,label.c_str(),-1,&text,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
              SelectObject(draw->nmcd.hdc,font);
              HPEN rule=CreatePen(PS_SOLID,1,app->dark?RGB(49,66,79):RGB(214,224,235));auto oldPen=SelectObject(draw->nmcd.hdc,rule);
              MoveToEx(draw->nmcd.hdc,cell.right-1,cell.top,nullptr);LineTo(draw->nmcd.hdc,cell.right-1,cell.bottom);
              SelectObject(draw->nmcd.hdc,oldPen);DeleteObject(rule);
              if(selected&&GetFocus()==app->queue&&draw->iSubItem==0){RECT focus=cell;InflateRect(&focus,-2,-2);DrawFocusRect(draw->nmcd.hdc,&focus);}
              return CDRF_SKIPDEFAULT;
            }
          }
        }
      }
      break;
    case WM_CTLCOLORBTN:
      if (app && app->dark &&
          (reinterpret_cast<HWND>(lparam) == app->categoryFolders ||
           reinterpret_cast<HWND>(lparam) == app->sound)) {
        HDC dc = reinterpret_cast<HDC>(wparam);
        SetBkColor(dc, RGB(248, 250, 252));
        SetTextColor(dc, RGB(26, 44, 62));
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
      }
      break;
    case WM_CTLCOLORSTATIC:
      if (app && (reinterpret_cast<HWND>(lparam) == app->brand ||
                  reinterpret_cast<HWND>(lparam) == app->heading)) {
        HDC dc = reinterpret_cast<HDC>(wparam);
        SetBkColor(dc, RGB(19, 41, 58));
        SetTextColor(dc, RGB(248, 250, 252));
        return reinterpret_cast<LRESULT>(app->headerBrush);
      }
      if (app && app->dark) {
        HDC dc = reinterpret_cast<HDC>(wparam);
        SetBkColor(dc, RGB(18, 30, 43));
        SetTextColor(dc, RGB(235, 242, 250));
        return reinterpret_cast<LRESULT>(app->darkBrush);
      }
      break;
    case WM_GETMINMAXINFO:
      {int dpi=GetDpiForWindow(window);MONITORINFO monitor{sizeof(monitor)};
      GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor);
      reinterpret_cast<MINMAXINFO *>(lparam)->ptMinTrackSize={
        std::min<LONG>(MulDiv(1120,dpi,96),monitor.rcWork.right-monitor.rcWork.left),
        std::min<LONG>(MulDiv(650,dpi,96),monitor.rcWork.bottom-monitor.rcWork.top)};}
      return 0;
    case WM_COMMAND:
      if(app && LOWORD(wparam)==FindTransfer && HIWORD(wparam)==EN_CHANGE){
        app->query=getText(app->findTransfer);
        KillTimer(window, 2);
        SetTimer(window, 2, 180, nullptr);
        return 0;
      }
      if (app &&
          (HIWORD(wparam) == BN_CLICKED ||
           (LOWORD(wparam) == Category && HIWORD(wparam) == LBN_SELCHANGE) ||
           (LOWORD(wparam) == ParallelLimit && HIWORD(wparam) == CBN_SELCHANGE)))
        command(app, LOWORD(wparam));
      return 0;
    case WM_TIMER:
      if (app && wparam == 2) {
        KillTimer(window, 2);
        rebuildQueue(app);
        return 0;
      }
      if (app && wparam == 3) {
        KillTimer(window, 3);
        (void)persistQueue(app);
        return 0;
      }
      if (app && wparam == 1) {
        auto now = std::chrono::steady_clock::now();
        for (size_t i = 0; i < app->items.size(); ++i) {
          auto &item = app->items[i];
          if (item.state == QueueState::Queued && item.notBefore > now) {
            auto remaining = std::chrono::duration_cast<std::chrono::seconds>(
                                 item.notBefore - now)
                                 .count() +
                             1;
            auto status =
                L"Scheduled in " + std::to_wstring(remaining) + L" seconds";
            if (status != item.status) {
              item.status = std::move(status);
              updateRow(app, i);
            }
          }
        }
        advance(app);
      }
      return 0;
    case WM_CONTEXTMENU:
      if (app && reinterpret_cast<HWND>(wparam) == app->queue) {
        POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        if (point.x != -1) {
          POINT local = point;
          ScreenToClient(app->queue, &local);
          LVHITTESTINFO hit{};hit.pt=local;
          int row=ListView_SubItemHitTest(app->queue,&hit);
          if(row>=0)setSelected(app,row);
          display(app);
        } else {
          RECT rect{};
          GetWindowRect(app->queue, &rect);
          point = {rect.left + 20, rect.top + 20};
        }
        if (!selection(app))
          return 0;
        HMENU menu = CreatePopupMenu();
        for (auto [id, button, label] :
             {std::tuple{Pause, app->pause, L"Pause"},
              std::tuple{Resume, app->resume, L"Resume / Retry"},
              std::tuple{Cancel, app->cancel, L"Cancel"},
              std::tuple{Remove, app->remove, L"Remove"},
              std::tuple{Details, app->details, L"Transfer details"},
              std::tuple{OpenLink, app->open, L"Open"}})
          AppendMenuW(menu,
                      MF_STRING |
                          (IsWindowEnabled(button) ? MF_ENABLED : MF_GRAYED),
                      id, label);
        int chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                    point.x, point.y, 0, window, nullptr);
        DestroyMenu(menu);
        if (chosen)
          command(app, chosen);
        return 0;
      }
      break;
    case progressMsg: {
      std::unique_ptr<Progress> progress(reinterpret_cast<Progress *>(lparam));
      auto index = app ? itemIndex(app, static_cast<size_t>(wparam))
                       : std::optional<size_t>{};
      if (index && app->transfers.contains(static_cast<size_t>(wparam))) {
        auto &item = app->items[*index];
        item.progress = std::move(*progress);
        if (item.status != item.progress.message && item.events.size() < 100)
          item.events.push_back(item.progress.message);
        item.status = item.progress.message;
        updateRow(app, *index);
      }
      return 0;
    }
    case completionMsg: {
      std::unique_ptr<Completion> result(
          reinterpret_cast<Completion *>(lparam));
      auto index = app ? itemIndex(app, static_cast<size_t>(wparam))
                       : std::optional<size_t>{};
      if (index && app->transfers.contains(static_cast<size_t>(wparam))) {
        app->transfers.erase(static_cast<size_t>(wparam));
        auto &item = app->items[*index];
        item.task = std::move(result->task);
        item.status = result->result.message;
        switch (result->result.state) {
        case State::Completed:
          item.state = QueueState::Completed;
          app->completedBytes += item.task.received;
          ++app->sessionCompleted;
          if(app->completedHistory.size()>=30)app->completedHistory.erase(app->completedHistory.begin());
          app->completedHistory.push_back(
              item.task.destination.filename().wstring() + L"  |  " +
              sizeText(static_cast<double>(item.task.received)));
          if(!app->historyPath.empty()){
            try{phoneway_history::saveHistory(app->historyPath,app->completedHistory);}
            catch(const std::exception&){item.events.push_back(L"Unable to persist download history.");}
          }
          if (SendMessageW(app->sound, BM_GETCHECK, 0, 0) == BST_CHECKED)
            MessageBeep(MB_OK);
          break;
        case State::Paused:
          item.state = QueueState::Paused;
          break;
        case State::Cancelled:
          item.state = QueueState::Cancelled;
          break;
        case State::Failed:
          item.state = QueueState::Failed;
          break;
        }
        item.progress.received = item.task.received;
        item.events.push_back(item.status);
        updateRow(app, *index);
        persistQueueSoon(app);
        if (app->closing) {
          if (app->transfers.empty())
            PostMessageW(window, WM_CLOSE, 0, 0);
        } else
          advance(app);
      }
      return 0;
    }
    case WM_CLOSE:
      if (app) {
        if (!app->transfers.empty()) {
          if (!app->closing &&
              MessageBoxW(window,app->queuePath.empty()?L"Cancel active transfers and close?":L"Pause active transfers, save unfinished jobs and close?",
                          L"Phoneway Download Manager",MB_YESNO|MB_ICONQUESTION)!=IDYES)return 0;
          app->closing=true;
          for(auto& [id,transfer]:app->transfers)transfer->action=app->queuePath.empty()?Action::Cancel:Action::Pause;
          report(app,app->queuePath.empty()?L"Cancelling active downloads…":L"Pausing active downloads and saving queue…");
          return 0;
        }
        if(!app->queuePath.empty()){
          KillTimer(window, 3);
          if(!persistQueue(app)){app->closing=false;return 0;}
        }else{
          bool partial=std::any_of(app->items.begin(),app->items.end(),[](const auto& item){return item.task.ownsPartial;});
          if(partial&&!app->closing&&MessageBoxW(window,L"Protected queue storage is unavailable. Discard unfinished partial downloads and close?",
                      L"Phoneway Download Manager",MB_YESNO|MB_ICONQUESTION)!=IDYES)return 0;
          for(auto& item:app->items)if(item.task.ownsPartial)discardPartial(item.task);
        }
      }
      break;
    case WM_DESTROY:
      KillTimer(window, 1);
      KillTimer(window, 2);
      KillTimer(window, 3);
      RevokeDragDrop(window);
      SetWindowLongPtrW(window, GWLP_USERDATA, 0);
      delete app;
      PostQuitMessage(0);
      return 0;
    }
  } catch (const std::exception &ex) {
    if (app)
      error(app, ex);
    return message == WM_CREATE ? -1 : 0;
  }
  return DefWindowProcW(window, message, wparam, lparam);
}
} // namespace
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
  SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  Gdiplus::GdiplusStartupInput gdip;ULONG_PTR graphicsToken=0;
  if(Gdiplus::GdiplusStartup(&graphicsToken,&gdip,nullptr)!=Gdiplus::Ok)return 1;
  OleInitialize(nullptr);
  INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_PROGRESS_CLASS|ICC_LISTVIEW_CLASSES};
  InitCommonControlsEx(&controls);
  WNDCLASSW cls{};
  cls.lpfnWndProc = proc;
  cls.hInstance = instance;
  cls.lpszClassName = L"PhonewayDownloadManager";
  cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
  cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  if (!RegisterClassW(&cls))
    return 1;
  HWND window = CreateWindowExW(
      0, cls.lpszClassName, L"Phoneway Download Manager",
      WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, MulDiv(1360,GetDpiForSystem(),96),
      MulDiv(760,GetDpiForSystem(),96), nullptr, nullptr, instance, nullptr);
  if (!window)
    return 1;
  ShowWindow(window, show);
  UpdateWindow(window);
  auto app = reinterpret_cast<App *>(GetWindowLongPtrW(window, GWLP_USERDATA));
  int argc = 0;
  auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (argv) {
    for (int i = 1; i + 1 < argc; i += 2) {
      if (std::wstring_view(argv[i]) == L"--destination") {
        app->directory = argv[i + 1];
        SetWindowTextW(app->destination, argv[i + 1]);
      } else if (std::wstring_view(argv[i]) == L"--url")
        SetWindowTextW(app->url, argv[i + 1]);
      else if (std::wstring_view(argv[i]) == L"--sha256")
        SetWindowTextW(app->hash, argv[i + 1]);
    }
    LocalFree(argv);
    try {
      if (!getText(app->url).empty())
        add(app);
    } catch (const std::exception &ex) {
      error(app, ex);
    }
  }
  MSG message{};
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    if(message.message==WM_KEYDOWN){
      int action=0;bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0;
      if(ctrl && message.wParam=='F'){
        SetFocus(app->findTransfer);
        SendMessageW(app->findTransfer,EM_SETSEL,0,-1);
        continue;
      }
      if(message.wParam==VK_ESCAPE && GetFocus()==app->findTransfer){
        SetWindowTextW(app->findTransfer,L"");
        SetFocus(app->queue);
        continue;
      }
      if(ctrl&&message.wParam=='N')action=NewTransfer;
      else if(message.wParam==VK_F1)action=Help;
      else if(message.wParam==VK_DELETE&&GetFocus()==app->queue)action=Remove;
      if(action){SendMessageW(window,WM_COMMAND,MAKEWPARAM(action,BN_CLICKED),0);continue;}
    }
    if (!IsDialogMessageW(window, &message)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
  }
  OleUninitialize();
  Gdiplus::GdiplusShutdown(graphicsToken);
  return static_cast<int>(message.wParam);
}
