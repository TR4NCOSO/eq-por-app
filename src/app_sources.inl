struct AppProcess {
 DWORD pid=0,parent=0;
 uint64_t created=0;
 std::wstring path,identity;
};
struct AppSession {
 DWORD pid;
 std::wstring endpoint;
 bool active,shared,volumeOn;
};
struct AppInventory {
 std::map<DWORD,AppProcess> processes;
 std::vector<AppSession> sessions;
 std::wstring multimediaDefault;
 bool complete=true;

 const AppProcess* process(DWORD pid){
  auto it=processes.find(pid);
  if(it==processes.end())return nullptr;
  auto& item=it->second;
  if(item.created)return &item;
  HANDLE handle=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
  if(!handle)return nullptr;
  FILETIME birth,exit,kernel,user;
  std::wstring path(32768,L'\0');
  DWORD length=DWORD(path.size());
  UINT32 packageLength=PACKAGE_FAMILY_NAME_MAX_LENGTH+1;
  wchar_t package[PACKAGE_FAMILY_NAME_MAX_LENGTH+1]{};
  if(GetProcessTimes(handle,&birth,&exit,&kernel,&user)&&
     QueryFullProcessImageNameW(handle,0,path.data(),&length)){
   path.resize(length);
   item.path=std::move(path);
   item.created=(uint64_t(birth.dwHighDateTime)<<32)|birth.dwLowDateTime;
   if(GetPackageFamilyName(handle,&packageLength,package)==ERROR_SUCCESS)
    item.identity=L"pkg:"+std::wstring(package);
   else{
    item.identity=L"exe:"+item.path;
    // Squirrel's Discord updates replace app-<version>, preserving the installation.
    auto dir=item.identity.find_last_of(L'\\');
    auto parent=dir==std::wstring::npos?dir:item.identity.find_last_of(L'\\',dir-1);
    if(parent!=std::wstring::npos&&
       _wcsnicmp(item.identity.c_str()+parent+1,L"app-",4)==0&&
       _wcsnicmp(item.identity.c_str()+dir+1,L"Discord",7)==0)
     item.identity.erase(parent,dir-parent);
   }
  }
  CloseHandle(handle);
  return item.created?&item:nullptr;
 }
 const AppProcess* parentOf(const AppProcess& child){
  auto* parent=process(child.parent);
  return parent&&parent->created<=child.created&&parent->pid!=child.pid?parent:nullptr;
 }
 const AppProcess* rootOf(DWORD pid){
  auto* root=process(pid);
  if(!root)return nullptr;
  for(auto* parent=parentOf(*root);parent;parent=parentOf(*root)){
   if(_wcsicmp(parent->identity.c_str(),root->identity.c_str())!=0)break;
   root=parent;
  }
  return root;
 }
 bool contains(DWORD root,DWORD child){
  if(root==child)return true;
  auto* item=process(child);
  for(unsigned depth=0;item&&depth<128;depth++){
   item=parentOf(*item);
   if(item&&item->pid==root)return true;
  }
  return false;
 }
};

AppInventory inspectApps(){
 AppInventory result;
 HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
 if(snapshot!=INVALID_HANDLE_VALUE){
  PROCESSENTRY32W entry{};entry.dwSize=sizeof(entry);
  result.complete=Process32FirstW(snapshot,&entry)!=FALSE;
  if(result.complete)do {
   auto& item=result.processes[entry.th32ProcessID];
   item.pid=entry.th32ProcessID;item.parent=entry.th32ParentProcessID;
  }while(Process32NextW(snapshot,&entry));
  CloseHandle(snapshot);
 }else result.complete=false;
 ComPtr<IMMDeviceEnumerator> en;
 ComPtr<IMMDeviceCollection> endpoints;
 if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&en)))||
    FAILED(en->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&endpoints))){
  result.complete=false;
  return result;
 }
 ComPtr<IMMDevice> defaultDevice;
 LPWSTR defaultId=nullptr;
 if(SUCCEEDED(en->GetDefaultAudioEndpoint(eRender,eMultimedia,&defaultDevice))&&
    SUCCEEDED(defaultDevice->GetId(&defaultId))){
  result.multimediaDefault=defaultId;CoTaskMemFree(defaultId);
 }
 UINT count=0;
 if(FAILED(endpoints->GetCount(&count)))result.complete=false;
 for(UINT n=0;n<count;n++){
  ComPtr<IMMDevice> device;
  ComPtr<IAudioSessionManager2> manager;
  ComPtr<IAudioSessionEnumerator> sessions;
  LPWSTR rawId=nullptr;
  int sessionCount=0;
  if(FAILED(endpoints->Item(n,&device))||FAILED(device->GetId(&rawId))){
   result.complete=false;continue;
  }
  const std::wstring id(rawId);CoTaskMemFree(rawId);
  if(FAILED(device->Activate(__uuidof(IAudioSessionManager2),CLSCTX_ALL,nullptr,&manager))||
     FAILED(manager->GetSessionEnumerator(&sessions))||FAILED(sessions->GetCount(&sessionCount))){
   result.complete=false;continue;
  }
  for(int j=0;j<sessionCount;j++){
   ComPtr<IAudioSessionControl> control;
   ComPtr<IAudioSessionControl2> info;
   AudioSessionState state;
   DWORD pid=0;
   if(FAILED(sessions->GetSession(j,&control))||FAILED(control.As(&info))||
      FAILED(info->GetState(&state))){result.complete=false;continue;}
   if(state==AudioSessionStateExpired||info->IsSystemSoundsSession()==S_OK)continue;
   auto owner=info->GetProcessId(&pid);
   if(FAILED(owner)||!pid){result.complete=false;continue;}
   ComPtr<ISimpleAudioVolume> volume;
   float gain=0;BOOL mutedSession=TRUE;
   const bool on=SUCCEEDED(info.As(&volume))&&SUCCEEDED(volume->GetMute(&mutedSession))&&
     SUCCEEDED(volume->GetMasterVolume(&gain))&&!mutedSession&&gain>0;
   result.sessions.push_back({pid,id,state==AudioSessionStateActive,owner!=S_OK,on});
  }
 }
 return result;
}

std::wstring appDisplayName(const std::wstring& path){
 DWORD ignored=0;
 std::vector<BYTE> data(GetFileVersionInfoSizeW(path.c_str(),&ignored));
 if(!data.empty()&&GetFileVersionInfoW(path.c_str(),0,DWORD(data.size()),data.data())){
  struct Translation {WORD language,codePage;};
  Translation* translations=nullptr;UINT size=0;
  if(VerQueryValueW(data.data(),L"\\VarFileInfo\\Translation",reinterpret_cast<void**>(&translations),&size)){
   for(UINT i=0;i<size/sizeof(Translation);i++){
    wchar_t key[64];
    swprintf_s(key,L"\\StringFileInfo\\%04x%04x\\FileDescription",translations[i].language,translations[i].codePage);
    wchar_t* value=nullptr;UINT length=0;
    if(VerQueryValueW(data.data(),key,reinterpret_cast<void**>(&value),&length)&&length>1)
     return std::wstring(value,std::min<size_t>(wcsnlen_s(value,length),128));
   }
  }
 }
 return path.substr(path.find_last_of(L"\\")+1);
}

bool ownApp(const AppProcess& process,AppInventory& inventory){
 if(inventory.contains(GetCurrentProcessId(),process.pid))return true;
 const auto filename=process.path.substr(process.path.find_last_of(L"\\")+1);
 return _wcsicmp(filename.c_str(),L"EQ.exe")==0||_wcsicmp(filename.c_str(),L"EQ-Por-App.exe")==0||
        _wcsicmp(filename.c_str(),L"EQ-Nativo.exe")==0||
        (_wcsnicmp(filename.c_str(),L"EQ-Por-App-",11)==0&&filename.size()>15&&
         _wcsicmp(filename.c_str()+filename.size()-4,L".exe")==0);
}

bool sameVirtualDestination(const std::wstring& source,const std::wstring& destination);
bool isCablePlayback(const std::wstring& id);
Settings settingsForAudio();
struct AppBinding {
 DWORD pid=0;
 uint64_t created=0;
 bool choseInstance=false;
 std::wstring status=L"Escolha um aplicativo";
};
std::array<AppBinding,4> appBindings{};
std::array<unsigned,4> directAppBuses{};
std::array<std::wstring,4> appLabels{};
std::wstring silentOutput;
std::wstring cablePlaybackWarning;
SystemProcesses systemProcesses{};

SystemProcesses automaticSystemProcesses(AppInventory& inventory,const std::array<DWORD,4>& separate,
                                       const SystemProcesses& previous){
 auto overlapsSeparate=[&](DWORD pid){
  return std::any_of(separate.begin(),separate.end(),[&](DWORD app){
   return app&&(inventory.contains(app,pid)||inventory.contains(pid,app));
  });
 };
 std::map<DWORD,bool> candidates;
 for(const auto& session:inventory.sessions){
  auto* root=inventory.rootOf(session.pid);
  if(!root||ownApp(*root,inventory))continue;
  if(overlapsSeparate(root->pid))root=inventory.process(session.pid);
  if(!root||overlapsSeparate(root->pid))continue;
  const auto filename=root->path.substr(root->path.find_last_of(L'\\')+1);
  if(_wcsicmp(filename.c_str(),L"voicemeeter.exe")==0||
     _wcsicmp(filename.c_str(),L"voicemeeterpro.exe")==0||
     _wcsicmp(filename.c_str(),L"voicemeeter8.exe")==0)continue;
  if(session.active||std::find(previous.begin(),previous.end(),root->pid)!=previous.end())
   candidates[root->pid]|=session.active;
 }
 std::vector<DWORD> selected;
 for(const auto& [pid,active]:candidates){
  const bool covered=std::any_of(candidates.begin(),candidates.end(),[&](const auto& other){
   return other.first!=pid&&inventory.contains(other.first,pid);
  });
  if(!covered)selected.push_back(pid);
 }
 std::stable_sort(selected.begin(),selected.end(),[&](DWORD a,DWORD b){return candidates.at(a)>candidates.at(b);});
 if(selected.size()>previous.size())selected.resize(previous.size());
 SystemProcesses next=previous;
 for(auto& pid:next)if(std::find(selected.begin(),selected.end(),pid)==selected.end())pid=0;
 for(DWORD pid:selected)if(std::find(next.begin(),next.end(),pid)==next.end())
  *std::find(next.begin(),next.end(),DWORD{0})=pid;
 return next;
}

struct AppInspection {
 AppInventory inventory;
 std::atomic<bool> ready{false};
};
std::shared_ptr<AppInspection> appInspection;
AppInventory currentApps;
bool haveAppInventory=false;

void refreshAppBindings(){
 if(!haveAppInventory)return;
 auto& inventory=currentApps;
 const bool cableIsDefault=isCablePlayback(inventory.multimediaDefault)||
  std::any_of(devices.begin(),devices.end(),[](const Endpoint& d){
   return (d.standard||d.communications)&&isCablePlayback(d.id);
  });
 bool externalCableSession=std::any_of(inventory.sessions.begin(),inventory.sessions.end(),[](const AppSession& session){
  return session.pid!=GetCurrentProcessId()&&session.active&&session.volumeOn&&isCablePlayback(session.endpoint);
 });
 cablePlaybackWarning=cableIsDefault?L"VB-CABLE é saída padrão do Windows":
  externalCableSession?L"Há um aplicativo conectado ao VB-CABLE fora do EQ":L"";
 decltype(directAppBuses) direct{};
 std::array<DWORD,4> separate{};
 std::set<DWORD> candidates;
 for(const auto& session:inventory.sessions){
  auto* root=inventory.rootOf(session.pid);
  if(root&&!ownApp(*root,inventory)&&!session.shared)candidates.insert(root->pid);
 }
 // Resolve only an unambiguous identity. A manually selected instance is
 // retained while alive and never silently switched to its sibling.
 for(int i=3;i<7;i++){
  auto& binding=appBindings[i-3];
  const auto& identity=connections.input[i];
  if(identity.empty()){binding={};continue;}
  auto* current=inventory.process(binding.pid);
  if(!current||current->created!=binding.created||ownApp(*current,inventory)||
     _wcsicmp(identity.c_str(),current->identity.c_str())!=0){
   binding.pid=0;binding.created=0;
   std::vector<const AppProcess*> matches;
   for(DWORD pid:candidates){
    auto* app=inventory.process(pid);
    if(app&&_wcsicmp(identity.c_str(),app->identity.c_str())==0)matches.push_back(app);
   }
   bool duplicateIdentity=false;
   for(int other=3;other<7;other++)
    if(other!=i&&_wcsicmp(connections.input[other].c_str(),identity.c_str())==0)duplicateIdentity=true;
   if(matches.size()==1&&!binding.choseInstance&&!duplicateIdentity){
    binding.pid=matches[0]->pid;binding.created=matches[0]->created;
   }else{
    binding.status=matches.size()>1||binding.choseInstance||duplicateIdentity?L"Escolha a instância":L"Aguardando o aplicativo";
   }
  }
 }
 for(int i=3;i<7;i++){
  auto& binding=appBindings[i-3];
  DWORD pid=binding.pid;
  if(pid){
   for(int other=3;other<7;other++){
    if(other==i||!appBindings[other-3].pid)continue;
    const DWORD assigned=appBindings[other-3].pid;
    if(inventory.contains(pid,assigned)||inventory.contains(assigned,pid)){
     pid=0;binding.status=L"Árvore em outra faixa";break;
    }
   }
  }
  separate[i-3]=pid;
  if(engineRequested)audio.setProcessCapture(i,pid);
  if(!pid){direct[i-3]=0;continue;}
  bool active=false,shared=false;
  for(const auto& session:inventory.sessions){
   if(!session.active||!inventory.contains(pid,session.pid))continue;
   active=true;
   shared|=session.shared;
   if(session.volumeOn)for(int bus=0;bus<Buses;bus++)
    if((bus>=3||isCablePlayback(connections.output[bus]))&&sameVirtualDestination(session.endpoint,connections.output[bus]))
     direct[i-3]|=1u<<bus;
  }
  const auto capture=audio.processCaptureResult(i);
  if(!engineRequested)binding.status=L"Pronto · inicie o áudio";
  else if(FAILED(capture)&&capture!=E_PENDING)binding.status=L"Falha na captura WASAPI";
  else if(shared)binding.status=L"Sessão compartilhada";
  else if(!active)binding.status=L"Aguardando reprodução";
  else if(!(metrics.inputsMask&(1u<<i)))binding.status=L"Conectando captura…";
  else binding.status=metrics.peak[i]>.00003f?L"Capturando":L"Sem sinal";
 }
 if(direct!=directAppBuses){
  directAppBuses=direct;
  if(engineRequested)audio.update(settingsForAudio());
 }
 if(engineRequested){
  auto next=settings.source[SystemSource].enabled?automaticSystemProcesses(inventory,separate,systemProcesses):SystemProcesses{};
  if(next!=systemProcesses){systemProcesses=next;audio.setSystemProcesses(systemProcesses);}
 }
}

void pollAppInventory(){
 if(appInspection){
  if(!appInspection->ready.load(std::memory_order_acquire))return;
  currentApps=std::move(appInspection->inventory);
  haveAppInventory=true;
  appInspection.reset();
  refreshAppBindings();
  return;
 }
 // A session manager can block inside a driver. Keep enumeration off the
 // window thread and allow only one outstanding inventory per instance.
 appInspection=std::make_shared<AppInspection>();
 std::thread([inspection=appInspection]{
  const auto result=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
  if(SUCCEEDED(result)){
   inspection->inventory=inspectApps();
   CoUninitialize();
  }else inspection->inventory.complete=false;
  inspection->ready.store(true,std::memory_order_release);
 }).detach();
}
