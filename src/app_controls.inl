void openVolumeMixer(){
 if(reinterpret_cast<INT_PTR>(ShellExecuteW(window,L"open",L"ms-settings:apps-volume",nullptr,nullptr,SW_SHOWNORMAL))<=32)
  notice=L"Abra Configurações do Windows → Sistema → Som → Mixer de volume.";
}

void selectApp(int stripIndex){
 auto inventory=currentApps;
 std::map<DWORD,std::wstring> choices;
 bool shared=false;
 for(const auto& session:inventory.sessions){
  const auto* root=inventory.rootOf(session.pid);
  if(!root||ownApp(*root,inventory))continue;
  if(session.shared){shared=true;continue;}
  bool used=false;
  for(int i=3;i<7;i++)if(i!=stripIndex&&appBindings[i-3].pid){
   const auto assigned=appBindings[i-3].pid;
   used|=inventory.contains(assigned,root->pid)||inventory.contains(root->pid,assigned);
  }
  if(!used&&choices.find(root->pid)==choices.end())choices.emplace(root->pid,appDisplayName(root->path));
 }
 std::vector<std::wstring> labels{L"Nenhum • remover associação"};
 std::vector<DWORD> ids{0};
 std::vector<std::pair<DWORD,std::wstring>> sorted(choices.begin(),choices.end());
 std::sort(sorted.begin(),sorted.end(),[](const auto& a,const auto& b){return _wcsicmp(a.second.c_str(),b.second.c_str())<0;});
 for(const auto& entry:sorted){
  auto label=entry.second;
  const auto* app=inventory.process(entry.first);
  const auto executable=app->path.substr(app->path.find_last_of(L"\\")+1);
  if(_wcsicmp(label.c_str(),executable.c_str())!=0)label+=L" ("+executable+L")";
  labels.push_back(label+L" · PID "+std::to_wstring(app->pid));
  ids.push_back(app->pid);
 }
 if(ids.size()==1&&connections.input[stripIndex].empty()){
  notice=shared?L"Sessões compartilhadas não podem ser isoladas. Toque áudio em outro aplicativo.":
   haveAppInventory?L"Toque áudio no aplicativo e abra o seletor novamente.":L"Consultando os aplicativos de áudio…";
  return;
 }
 const int choice=popup(labels);
 if(choice<0)return;
 if(choice==0){
  connections.input[stripIndex].clear();
  appBindings[stripIndex-3]={};
  appLabels[stripIndex-3].clear();
 }else{
  const auto* chosen=inventory.process(ids[choice]);
  AppInventory live;
  live.processes.try_emplace(chosen->pid,AppProcess{chosen->pid});
  const auto* process=live.process(chosen->pid);
  if(!process||process->created!=chosen->created){
   notice=L"A instância encerrou. Abra o seletor novamente.";return;
  }
  unsigned instances=0;
  std::set<DWORD> roots;
  for(const auto& session:inventory.sessions){
   const auto* root=inventory.rootOf(session.pid);
   if(root&&_wcsicmp(root->identity.c_str(),chosen->identity.c_str())==0)roots.insert(root->pid);
  }
  instances=unsigned(roots.size());
  auto& binding=appBindings[stripIndex-3];
  binding={};binding.pid=chosen->pid;binding.created=chosen->created;binding.choseInstance=instances>1;
  connections.input[stripIndex]=chosen->identity;
  appLabels[stripIndex-3]=choices.at(chosen->pid);
 }
 if(engineRequested)audio.setProcessCapture(stripIndex,0);
 refreshAppBindings();
 push();
}
