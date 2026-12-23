#define WIN32_LEAN_AND_MEAN
#include "version.h"
#include "resource.h"
#include "audio.h"
#include "telemetry.h"
#include "profiles.h"
#include <windowsx.h>
#include <commctrl.h>
#include <charconv>
#include <d2d1.h>
#include <dwrite.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <sstream>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <chrono>
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"version.lib")
#ifdef EQ_BY_APP
#include "audio_recovery.h"
#include <complex>
#include <audiopolicy.h>
#include <appmodel.h>
#include <tlhelp32.h>
#include <map>
#include <set>
#endif
using Microsoft::WRL::ComPtr;
using namespace eq;
namespace {
HWND window;HINSTANCE instance;ComPtr<ID2D1Factory> factory;ComPtr<IDWriteFactory> writeFactory;ComPtr<ID2D1HwndRenderTarget> target;ComPtr<ID2D1SolidColorBrush> brush;
ComPtr<IDWriteTextFormat> normal,fontSmall,title;Audio audio;Settings settings;Connections connections;std::vector<Endpoint> devices;Metrics metrics;
std::array<std::wstring,Sources> names={L"MIC 1",L"MIC 2",L"MIC 3",L"SPOTIFY",L"DISCORD",L"JOGO",L"SISTEMA",L"PLAYER",L"SISTEMA"};
std::array<std::array<float,161>,3> micResponse{};std::array<int,Sources+Buses> presets{};int microphones=0,scroll=0;float sx=1,sy=1;std::wstring home,scene=L"Padrão",notice;
std::array<std::wstring,Sources+Buses> customPresetNames{};std::array<int,Sources+Buses> channelColors{};
std::thread telemetryThread;HANDLE telemetryStop,telemetryRefresh;std::mutex telemetryMutex;Telemetry telemetry;std::wstring wifi,telemetryTime;ULONGLONG telemetryTick=0;
bool dirty=false,engineRequested=false,devicesChanged=false;
std::wstring namedScenePath;
Connections startedConnections;
#ifdef EQ_BY_APP
recovery::Schedule recoverySchedule;
std::shared_ptr<recovery::Request> audioRepair;
std::wstring recoveryStatus;
#endif
std::array<float,3> recentVoiceLevel{-180,-180,-180};
ULONGLONG lastVoiceLevel=0;
void updateVoiceLevel(){
 const auto now=GetTickCount64();
 const float decay=float(now-lastVoiceLevel)*.015f;
 lastVoiceLevel=now;
 for(int mic=0;mic<3;mic++)
  recentVoiceLevel[mic]=std::max(metrics.compressorLevel[mic],recentVoiceLevel[mic]-decay);
}
std::thread fileThread;bool fileBusy=false;
class DeviceEvents final:public IMMNotificationClient {
 std::atomic<ULONG> refs{1};HWND owner;
 void notify(){PostMessageW(owner,WM_APP+1,0,0);}
public:
 explicit DeviceEvents(HWND h):owner(h){}
 ULONG STDMETHODCALLTYPE AddRef()override{return ++refs;}ULONG STDMETHODCALLTYPE Release()override{auto n=--refs;if(!n)delete this;return n;}
 HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out)override{if(!out)return E_POINTER;*out=nullptr;if(id==__uuidof(IUnknown)||id==__uuidof(IMMNotificationClient)){*out=static_cast<IMMNotificationClient*>(this);AddRef();return S_OK;}return E_NOINTERFACE;}
 HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR,DWORD)override{notify();return S_OK;}HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR)override{notify();return S_OK;}HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR)override{notify();return S_OK;}
 HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow,ERole,LPCWSTR)override{notify();return S_OK;}HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR,const PROPERTYKEY)override{notify();return S_OK;}
};
struct Hit {D2D1_RECT_F r;int action,index,value;};std::vector<Hit> hits;int drag=-1;bool recording=false;std::chrono::steady_clock::time_point recordStart;
constexpr int ListenAppBusAction=38, AppMonitorOptionsAction=39;
#ifdef EQ_BY_APP
constexpr int ListenMicOnA1Action=40;
#endif
constexpr D2D1_COLOR_F base={.10f,.16f,.20f,1},card={.14f,.22f,.27f,1},panel={.18f,.27f,.32f,1},line={.26f,.36f,.41f,1},ink={.90f,.94f,.96f,1},muted={.62f,.73f,.79f,1},mint={.43f,.80f,.65f,1},coral={.91f,.49f,.43f,1},dark={.07f,.12f,.16f,1};
constexpr const wchar_t* busName[]={L"A1",L"A2",L"A3",L"B1",L"B2"};
constexpr const wchar_t* presetName[]={L"Plano",L"Voz",L"Música",L"Filmes",L"Jogos",L"Personalizado"};
D2D1_COLOR_F channelColor(int i,bool physical){switch(channelColors[i]){case 1:return mint;case 2:return coral;case 3:return D2D1::ColorF(.45f,.66f,.80f);case 4:return D2D1::ColorF(.86f,.74f,.42f);default:return physical?coral:mint;}}
Strip& strip(int i){return i<Sources?settings.source[i]:settings.bus[i-Sources];}
std::string utf8(const std::wstring& s);
double response(const Strip&,double);
std::wstring num(float v,int precision=1){std::wostringstream o;o<<std::fixed<<std::setprecision(precision)<<v;return o.str();}
std::wstring endpointName(const std::wstring& id){for(auto& d:devices)if(d.id==id)return d.name;return id.empty()?L"Selecionar dispositivo":L"Desconectado / aguardando";}
std::wstring shortEndpoint(const std::wstring& id){if(id.empty())return L"Selecionar";auto n=endpointName(id);if(n.find(L"MCHOSE")!=std::wstring::npos)return L"MCHOSE";if(n.find(L"HyperX")!=std::wstring::npos)return n.find(L"Game")!=std::wstring::npos?L"HyperX Game":L"HyperX Chat";return n;}
std::wstring endpointDetails(){std::wstring result=L"Saídas selecionadas (formato de mixagem Windows, não do rádio):\n";for(int b=0;b<Buses;b++){result+=std::wstring(busName[b])+L": "+endpointName(connections.output[b])+L"\n";for(auto& d:devices)if(d.id==connections.output[b])result+=L"  "+std::to_wstring(d.rate)+L" Hz / "+std::to_wstring(d.channels)+L" canais • "+d.transport+L"\n  ContainerId: "+(d.containerId.empty()?L"indisponível":d.containerId)+(d.standard?L" • padrão de reprodução":L"")+(d.communications?L" • padrão de comunicação":L"")+L"\n";}return result;}
bool virtualDevice(const Endpoint& d){return d.eqPair||d.name.find(L"Voicemeeter")!=std::wstring::npos||d.name.find(L"CABLE")!=std::wstring::npos||d.name.find(L"Virtual")!=std::wstring::npos;}
#ifdef EQ_BY_APP
constexpr auto internalBus=L"eq:internal";
#include "app_sources.inl"
#endif
const Endpoint* captureFor(const Endpoint& render){
 if(render.capture||!render.eqPair)return nullptr;
 const Endpoint* found=nullptr;
 for(const auto& d:devices)if(d.capture&&d.eqPair==render.eqPair){if(found)return nullptr;found=&d;}
 return found;
}
unsigned busPair(int bus){return unsigned(bus<3?bus+7:bus+2);}
#ifdef EQ_BY_APP
const wchar_t* vbCableLabel(int bus){return bus==3?L"CABLE-A":L"CABLE-B";}
bool vbCableEndpoint(const Endpoint& d,int bus){
 const bool basic=bus<0;
 const wchar_t letter=bus==3?L'A':L'B';
 const std::wstring endpoint=std::wstring(basic?L"CABLE":vbCableLabel(bus))+(d.capture?L" Output":L" Input");
 const std::wstring model=basic?L"VB-Audio Virtual Cable":std::wstring(L"VB-Audio Cable ")+letter;
 const std::wstring alternate=basic?model:std::wstring(L"VB-Audio CABLE-")+letter;
 const auto open=d.name.find(L" (");
 if(open==std::wstring::npos||d.name.back()!=L')')return false;
 const auto label=d.name.substr(0,open);
 if(_wcsicmp(label.c_str(),endpoint.c_str())!=0&&
    !(basic&&!d.capture&&_wcsicmp(label.c_str(),L"CABLE In 16ch")==0))return false;
 auto adapter=d.name.substr(open+2,d.name.size()-open-3);
 const auto prefix=adapter.find(L"- ");
 if(prefix!=std::wstring::npos&&prefix>0&&adapter.find_first_not_of(L"0123456789") == prefix)
  adapter.erase(0,prefix+2);
 return _wcsicmp(adapter.c_str(),model.c_str())==0||_wcsicmp(adapter.c_str(),alternate.c_str())==0;
}
bool isCablePlayback(const std::wstring& id){
 if(id.empty())return false;
 return std::any_of(devices.begin(),devices.end(),[&](const Endpoint& d){
  return !d.capture&&d.id==id&&(vbCableEndpoint(d,-1)||vbCableEndpoint(d,3)||vbCableEndpoint(d,4));
 });
}
const Endpoint* voicemeeterCapture(const Endpoint& render){
 const auto split=render.name.find(L" (");
 if(split==std::wstring::npos||render.name.find(L"VB-Audio Voicemeeter VAIO",split)==std::wstring::npos)return nullptr;
 const auto name=render.name.substr(0,split);
 const wchar_t* capture=nullptr;
 if(_wcsicmp(name.c_str(),L"Voicemeeter Input")==0)capture=L"Voicemeeter Out B1 (";
 else if(_wcsicmp(name.c_str(),L"Voicemeeter AUX Input")==0||_wcsicmp(name.c_str(),L"voice meeter aux")==0)capture=L"Voicemeeter Out B2 (";
 else if(_wcsicmp(name.c_str(),L"Voicemeeter VAIO3 Input")==0)capture=L"Voicemeeter Out B3 (";
 if(!capture)return nullptr;
 const Endpoint* found=nullptr;
 for(const auto& d:devices)if(d.capture&&d.name.find(capture)==0&&d.name.find(L"VB-Audio Voicemeeter VAIO")!=std::wstring::npos){
  if(found)return nullptr;
  found=&d;
 }
 return found;
}
#endif
const Endpoint* busCaptureFor(const Endpoint& render,int bus){
 if(render.capture)return nullptr;
#ifdef EQ_BY_APP
 int cable=0;
 for(int candidate:{-1,3,4})if(vbCableEndpoint(render,candidate)){cable=candidate;break;}
 if(cable){
  const Endpoint* found=nullptr;
  for(const auto& d:devices)if(d.capture&&vbCableEndpoint(d,cable)){
   if(found)return nullptr;
   found=&d;
  }
  return found;
 }
 if(bus>=3&&!render.eqPair)return voicemeeterCapture(render);
#endif
 return render.eqPair==busPair(bus)?captureFor(render):nullptr;
}
#ifdef EQ_BY_APP
const Endpoint* renderForCapture(const Endpoint& capture,int bus){
 const Endpoint* preferred=nullptr;
 const Endpoint* multichannel=nullptr;
 for(const auto& d:devices)if(busCaptureFor(d,bus)==&capture){
  auto& slot=vbCableEndpoint(capture,-1)&&d.name.find(L"CABLE In 16ch (")==0?multichannel:preferred;
  if(slot)return nullptr;
  slot=&d;
 }
 return preferred?preferred:multichannel;
}
#endif
const Endpoint* busCapture(int bus){
 for(const auto& d:devices)if(d.id==connections.output[bus])return busCaptureFor(d,bus);
 return nullptr;
}
#ifdef EQ_BY_APP
bool sameVirtualDestination(const std::wstring& source,const std::wstring& destination){
 if(destination.empty()||destination==internalBus)return false;
 if(source==destination)return true;
 const Endpoint* sourceEndpoint=nullptr;
 const Endpoint* destinationEndpoint=nullptr;
 for(const auto& d:devices)if(!d.capture){
  if(d.id==source)sourceEndpoint=&d;
  if(d.id==destination)destinationEndpoint=&d;
 }
 if(!sourceEndpoint||!destinationEndpoint)return false;
 // The basic driver exposes stereo and multichannel playback to one capture.
 return vbCableEndpoint(*destinationEndpoint,-1)&&vbCableEndpoint(*sourceEndpoint,-1);
}
#endif
bool busDestination(const Endpoint& d,int bus){
 if(d.capture)return false;
#ifdef EQ_BY_APP
 return bus>=3||!virtualDevice(d)||(d.eqPair==0&&busCaptureFor(d,bus));
#else
 if(bus<3&&!virtualDevice(d))return true;
 return busCaptureFor(d,bus)!=nullptr;
#endif
}
#ifdef EQ_BY_APP
void migrateAppBuses(){
 if(!connections.output[3].empty()&&connections.output[3]==connections.output[4]){
  const auto* shared=busCapture(3);
  if(shared){
   const auto b1=shared->name.find(L"Voicemeeter Out B1 (")==0;
   const auto b2=shared->name.find(L"Voicemeeter Out B2 (")==0;
   if(b1||b2){
    const auto expected=b1?L"Voicemeeter Out B2 (":L"Voicemeeter Out B1 (";
    for(const auto& render:devices)if(!render.capture){
     const auto* capture=voicemeeterCapture(render);
     if(capture&&capture->name.find(expected)==0){
      connections.output[b1?4:3]=render.id;
      dirty=true;
      break;
     }
    }
   }
  }
 }
}
#endif
const Endpoint* sourceRender(int index){
 for(const auto& d:devices)if(d.id==connections.input[index]&&d.eqPair==unsigned(index-2)&&captureFor(d))return &d;
 return nullptr;
}
std::wstring virtualOutputLabel(int bus){
 if(busCapture(bus)){
  return L"EQ Virtual Audio "+std::wstring(bus==3?L"B1":L"B2");
 }
 return connections.output[bus].empty()?L"Selecionar cabo":L"Cabo indisponível";
}
void showVirtualOutputs(){
#ifdef EQ_BY_APP
 std::wstring body=L"Selecione o destino no EQ e ative o envio da faixa para o bus. Use a captura correspondente como entrada no aplicativo que recebe o áudio.\n\n";
 for(int b=0;b<Buses;b++){
  const auto* capture=busCapture(b);
  if(capture||b>=3)body+=std::wstring(busName[b])+L": "+(capture?capture->name:L"sem captura virtual associada")+L"\n";
 }
 body+=L"\nPara Voicemeeter Out B1, ligue B1 na faixa VAIO no Voicemeeter. Para Voicemeeter Out B2, ligue B2 na faixa AUX. Em A1–A3 também é possível escolher CABLE Input para enviar a CABLE Output.";
#else
 std::wstring body=L"Em Dispositivos, escolha Associar driver EQ. Para receber o áudio do EQ em outro aplicativo, selecione como entrada/microfone:\n\n";
 bool missing=false;
 for(int b=0;b<Buses;b++){
  const auto* capture=busCapture(b);
  if(b<3&&!capture)continue;
  missing|=capture==nullptr;
  body+=std::wstring(busName[b])+L": "+(capture?capture->name:L"par EQ nativo indisponível ou sem captura ativa")+L"\n";
 }
 if(missing)body+=L"\nVerifique se o driver EQ está iniciado e se os endpoints de reprodução e gravação estão habilitados no Windows. Depois selecione a saída B1/B2 manualmente.\n";
 body+=L"\nEm A1–A3, você pode escolher um dispositivo físico ou o cabo virtual correspondente. "
       L"O botão de envio da fonte envia só aquela faixa. O Mute do master corta todo o bus. "
       L"Use os cabos desses buses somente como entradas de captura nos aplicativos consumidores. "
       L"Envie a reprodução dos programas para as quatro saídas EQ Virtual Audio das fontes. Microfones físicos continuam selecionáveis separadamente.";
#endif
 MessageBoxW(window,body.c_str(),L"Saídas virtuais do EQ",MB_OK|MB_ICONINFORMATION);
}
bool isReturnRoute(int source,int bus){
 if(source>=3||connections.input[source].empty())return false;
 const auto* capture=busCapture(bus);
 return capture&&capture->id==connections.input[source];
}
bool isDirectAppRoute(int source,int bus){
#ifdef EQ_BY_APP
 return source>=3&&source<7&&(directAppBuses[source-3]&(1u<<bus));
#else
 (void)source;(void)bus;return false;
#endif
}
bool canMonitorOn(int bus){
 if(bus<0||bus>=FirstAppBus)return false;
 const auto& id=connections.output[bus];
 if(id.empty()||std::count(connections.output.begin(),connections.output.end(),id)!=1||
    std::find(connections.input.begin(),connections.input.end(),id)!=connections.input.end())return false;
 return std::any_of(devices.begin(),devices.end(),[&](const Endpoint& d){
  return !d.capture&&d.id==id&&!virtualDevice(d);
 });
}
bool validAppMonitor(const AppMonitorSettings& monitor){
 if(monitor.source<FirstAppBus||monitor.source>=Buses||!canMonitorOn(monitor.outputBus()))return false;
 if(monitor.a1Mic<0)return true;
 const int mic=monitor.a1Mic,bus=monitor.source;
 return mic<microphones&&settings.source[mic].send[bus]&&!isReturnRoute(mic,bus)&&busCapture(bus);
}
Settings settingsForAudio(){
 auto effective=settings;
 if(!validAppMonitor(effective.appMonitor))effective.appMonitor.stop();
 for(int b=0;b<Buses;b++){
  for(int i=3;i<7;i++)if(isDirectAppRoute(i,b))effective.source[i].send[b]=false;
  for(int i=0;i<3;i++)if(isReturnRoute(i,b)){
   effective.source[i].send[b]=false;
   if(b==0)effective.source[i].monitor=false;
  }
 }
 return effective;
}
void push(bool markDirty=true){
 if(markDirty)dirty=true;
 if(settings.appMonitor.a1Mic>=0&&!validAppMonitor(settings.appMonitor))settings.appMonitor.stop();
 prepare(settings);
 for(int c=0;c<3;c++)for(int px=0;px<161;px++)micResponse[c][px]=float(response(settings.source[c],20*pow(1000.,px/160.))-settings.source[c].preamp);
 if(engineRequested&&!audio.update(settingsForAudio()))notice=L"Fila de controle cheia; tente novamente";
 if(window)InvalidateRect(window,nullptr,FALSE);
}
#ifdef EQ_BY_APP
constexpr auto sceneMagic=L"EQAPPSCENE";
constexpr auto localFolder=L"\\EQPorApp";
constexpr auto sceneFilter=L"Cena EQ Por App\0*.eqappscene\0\0";
constexpr auto sceneExtension=L"eqappscene";
constexpr auto windowTitle=L"EQ Por App • Mixer";
constexpr auto startupEntry=L"EQPorApp";
constexpr auto preferencesKey=L"Software\\EQPorApp";
#else
constexpr auto sceneMagic=L"EQSCENE";
constexpr auto localFolder=L"\\EQNative";
constexpr auto sceneFilter=L"Cena EQ\0*.eqscene\0\0";
constexpr auto sceneExtension=L"eqscene";
constexpr auto windowTitle=L"EQ • Mixer nativo — desenvolvimento";
constexpr auto startupEntry=L"EQNative";
constexpr auto preferencesKey=L"Software\\EQNative";
#endif
constexpr auto runKey=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
bool minimizeOnClose=false;

bool startsWithWindows(){
 return RegGetValueW(HKEY_CURRENT_USER,runKey,startupEntry,RRF_RT_REG_SZ,nullptr,nullptr,nullptr)==ERROR_SUCCESS;
}
LSTATUS setStartsWithWindows(bool enabled){
 if(!enabled){
  const auto status=RegDeleteKeyValueW(HKEY_CURRENT_USER,runKey,startupEntry);
  return status==ERROR_FILE_NOT_FOUND?ERROR_SUCCESS:status;
 }
 wchar_t path[32768];
 const DWORD length=GetModuleFileNameW(nullptr,path,DWORD(std::size(path)));
 if(!length)return GetLastError();
 if(length>=std::size(path))return ERROR_INSUFFICIENT_BUFFER;
 const std::wstring command=L"\""+std::wstring(path,length)+L"\"";
 // Windows limits Run entries to 260 characters.
 if(command.size()>260)return ERROR_FILENAME_EXCED_RANGE;
 return RegSetKeyValueW(HKEY_CURRENT_USER,runKey,startupEntry,REG_SZ,
                       command.c_str(),DWORD((command.size()+1)*sizeof(wchar_t)));
}
void toggleMinimizeOnClose(){
 const DWORD value=minimizeOnClose?0:1;
 if(RegSetKeyValueW(HKEY_CURRENT_USER,preferencesKey,L"MinimizeOnClose",REG_DWORD,&value,sizeof(value))==ERROR_SUCCESS){
  minimizeOnClose=value!=0;
  notice=minimizeOnClose?L"O X agora minimiza o EQ. Use Menu → Sair para fechar.":L"O X agora fecha o EQ.";
 }else notice=L"Não foi possível salvar a opção de minimizar.";
}
constexpr int sceneVersion=
#ifdef EQ_BY_APP
 4;
#else
 3;
#endif
std::wstring lastScenePath(){return home+L"\\last.eqscene";}
bool save(const std::wstring& path,int version=sceneVersion,bool snapshot=false){
 std::wostringstream f;f<<sceneMagic<<L' '<<version<<L'\n'<<microphones<<L' '<<std::quoted(scene)<<L'\n';
#ifdef EQ_BY_APP
 f<<std::quoted(silentOutput);
 for(const auto& label:appLabels)f<<L' '<<std::quoted(label);
 f<<L'\n';
#endif
 for(int i=0;i<Sources+Buses;i++){if(i==SystemSource&&version<4)continue;auto& s=strip(i);f<<std::quoted(i<Sources?connections.input[i]:connections.output[i-Sources])<<L' '<<std::quoted(i<Sources?names[i]:std::wstring(busName[i-Sources]))<<L' '<<presets[i];if(version>=2)f<<L' '<<channelColors[i]<<L' '<<std::quoted(customPresetNames[i]);f<<L'\n';
 f<<s.enabled<<L' '<<s.mute<<L' '<<s.solo<<L' '<<s.mono<<L' '<<s.bypass<<L' '<<s.graphic<<L' '<<s.parametric<<L' '<<s.monitor<<L' '<<s.db<<L' '<<s.preamp<<L' '<<s.pan<<L' '<<s.compressor<<L' '<<s.gate<<L' '<<s.ceiling<<L'\n';
 for(int b=0;b<Buses;b++)f<<s.send[b]<<L' '<<s.sendDb[b]<<L' ';for(float v:s.eq)f<<v<<L' ';f<<L'\n';for(auto& p:s.peq)f<<p.enabled<<L' '<<p.hz<<L' '<<p.db<<L' '<<p.q<<L' '<<p.type<<L'\n';if(version>=3){for(float value:s.mic)f<<value<<L' ';f<<L'\n';}}
 if(snapshot)f<<L"ACTIVE_SCENE "<<std::quoted(namedScenePath)<<L'\n';
 auto bytes=utf8(f.str());auto temp=path+L".tmp";std::ofstream file(temp,std::ios::binary|std::ios::trunc);file.write(bytes.data(),bytes.size());file.close();if(!file){notice=L"Falha ao salvar cena";return false;}CopyFileW(path.c_str(),(path+L".bak").c_str(),FALSE);if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){notice=L"Falha ao substituir cena; arquivo anterior preservado";return false;}
 dirty=false;notice=L"Cena salva";return true;
}
bool saveLastScene(){return save(lastScenePath(),sceneVersion,true);}
void saveCurrentScene(){
 if(!namedScenePath.empty()&&!save(namedScenePath))return;
 if(!saveLastScene()){dirty=true;notice=L"Falha ao salvar a cena de inicialização";}
}
bool load(const std::wstring& path,bool snapshot=false){
 std::ifstream file(path,std::ios::binary);if(!file)return false;file.seekg(0,std::ios::end);if(file.tellg()>1024*1024)return false;file.seekg(0);std::string bytes((std::istreambuf_iterator<char>(file)),{});int chars=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data(),int(bytes.size()),nullptr,0);if(!chars)return false;std::wstring decoded(chars,0);MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data(),int(bytes.size()),decoded.data(),chars);std::wistringstream f(decoded);std::wstring magic;int version=0,count=0;Settings candidate;Connections conn;auto newNames=names;auto pr=presets;std::wstring sc;
 std::array<std::wstring,Sources+Buses> custom{};std::array<int,Sources+Buses> colors{};
 f>>magic>>version>>count>>std::quoted(sc);if(magic!=sceneMagic||(version<1||version>sceneVersion)||count<0||count>3)return false;
#ifdef EQ_BY_APP
 std::wstring destination;
 decltype(appLabels) labels;
 f>>std::quoted(destination);
 for(auto& label:labels){f>>std::quoted(label);if(label.size()>128)return false;}
#endif
 for(int i=0;i<Sources+Buses;i++){if(i==SystemSource&&version<4)continue;auto& s=i<Sources?candidate.source[i]:candidate.bus[i-Sources];std::wstring name;f>>std::quoted(i<Sources?conn.input[i]:conn.output[i-Sources])>>std::quoted(name)>>pr[i];if(version>=2)f>>colors[i]>>std::quoted(custom[i]);if(pr[i]<0||pr[i]>5||colors[i]<0||colors[i]>4||name.size()>128||custom[i].size()>128)return false;if(i<Sources)newNames[i]=name;
 f>>s.enabled>>s.mute>>s.solo>>s.mono>>s.bypass>>s.graphic>>s.parametric>>s.monitor>>s.db>>s.preamp>>s.pan>>s.compressor>>s.gate>>s.ceiling;
 for(int b=0;b<Buses;b++)f>>s.send[b]>>s.sendDb[b];for(float& v:s.eq)f>>v;for(auto& p:s.peq)f>>p.enabled>>p.hz>>p.db>>p.q>>p.type;if(version>=3)for(float& value:s.mic)f>>value;for(int k=0;k<MicParamCount;k++)if(!std::isfinite(s.mic[k])||s.mic[k]<MicMin[k]||s.mic[k]>MicMax[k])return false;
 if(!f||!std::isfinite(s.db)||s.db < -60||s.db>12||!std::isfinite(s.pan)||fabs(s.pan)>1||!std::isfinite(s.preamp)||fabs(s.preamp)>24||!std::isfinite(s.compressor)||s.compressor<1||s.compressor>10||!std::isfinite(s.gate)||s.gate < -90||s.gate>0||!std::isfinite(s.ceiling)||s.ceiling < -24||s.ceiling>0)return false;
 for(float v:s.eq)if(!std::isfinite(v)||fabs(v)>12)return false;for(auto& p:s.peq)if(!std::isfinite(p.hz)||p.hz<10||p.hz>23520||!std::isfinite(p.db)||fabs(p.db)>12||!std::isfinite(p.q)||p.q<.1f||p.q>20||p.type<0||p.type>2)return false;
 for(float v:s.sendDb)if(!std::isfinite(v)||v < -60||v>12)return false;
 }
 for(int i=count;i<3;i++)if(!conn.input[i].empty())return false;
#ifdef EQ_BY_APP
 if(!conn.input[SystemSource].empty())return false;
 if(version<4){
  candidate.source[SystemSource].send[0]=true;
  newNames[SystemSource]=L"SISTEMA";
  pr[SystemSource]=0;
  if(newNames[6]==L"SISTEMA")newNames[6]=L"APP 4";
 }
#endif
 audio.stop();engineRequested=false;
#ifdef EQ_BY_APP
 for(int i=3;i<7;i++)audio.setProcessCapture(i,0);
 systemProcesses={};audio.setSystemProcesses(systemProcesses);
 appBindings={};directAppBuses={};silentOutput=std::move(destination);appLabels=std::move(labels);
#endif
 if(snapshot){
  std::wstring marker,original;
  namedScenePath.clear();
  if(f>>marker&&marker==L"ACTIVE_SCENE"&&f>>std::quoted(original)&&original.size()<32768&&
     _wcsicmp(original.c_str(),lastScenePath().c_str())!=0)namedScenePath=std::move(original);
 }else namedScenePath=path;
 settings=candidate;connections=conn;microphones=count;names=newNames;presets=pr;customPresetNames=custom;channelColors=colors;scene=sc;push();dirty=false;return true;
}
std::wstring fileDialog(bool saving,const wchar_t* filter,const wchar_t* extension){wchar_t path[32768]{};OPENFILENAMEW of{sizeof(of)};of.hwndOwner=window;of.lpstrFile=path;of.nMaxFile=32768;of.lpstrFilter=filter;of.lpstrDefExt=extension;of.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|(saving?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);return (saving?GetSaveFileNameW(&of):GetOpenFileNameW(&of))?path:L"";}
void applyPreset(int index,int preset){auto& s=strip(index);s.eq.fill(0);if(preset==1){s.eq[0]=-9;s.eq[1]=-6;s.eq[4]=-2;s.eq[6]=3;s.eq[7]=2;}if(preset==2){s.eq[2]=2;s.eq[3]=1;s.eq[8]=2;}if(preset==3){s.eq[1]=3;s.eq[2]=2;s.eq[7]=2;}if(preset==4){s.eq[0]=-4;s.eq[2]=-2;s.eq[6]=3;s.eq[7]=3;}s.preamp=0;s.graphic=true;s.parametric=false;s.bypass=false;prepare(s);if(preset){double peak=0;for(int n=0;n<256;n++)peak=std::max(peak,response(s,20*pow(1176.,n/255.)));s.preamp=-float(std::min(24.,peak+.5));}presets[index]=preset;customPresetNames[index].clear();push();}
#include "mixer_view.inl"
int popup(const std::vector<std::wstring>& labels){HMENU menu=CreatePopupMenu();for(size_t i=0;i<labels.size();i++)AppendMenuW(menu,MF_STRING,UINT_PTR(i+1),labels[i].c_str());POINT pt;GetCursorPos(&pt);int choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,pt.x,pt.y,0,window,nullptr);DestroyMenu(menu);return choice-1;}
bool startAudio();
#ifdef EQ_BY_APP
#include "app_controls.inl"
#endif
std::wstring busProfilePath(const std::wstring& id){uint64_t h=1469598103934665603ULL;for(wchar_t c:id){h^=c;h*=1099511628211ULL;}return home+L"\\device-"+std::to_wstring(h)+L".eqprofile";}
void busProfile(int bus,bool saving){if(connections.output[bus].empty())return;auto& s=settings.bus[bus];auto path=busProfilePath(connections.output[bus]);if(saving){std::wofstream f(path);f<<s.preamp<<L' '<<s.graphic<<L' '<<s.parametric<<L'\n';for(float v:s.eq)f<<v<<L' ';for(auto& p:s.peq)f<<p.enabled<<L' '<<p.hz<<L' '<<p.db<<L' '<<p.q<<L' '<<p.type<<L' ';}
 else {Strip candidate;std::wifstream f(path);f>>candidate.preamp>>candidate.graphic>>candidate.parametric;for(float& v:candidate.eq)f>>v;for(auto& p:candidate.peq)f>>p.enabled>>p.hz>>p.db>>p.q>>p.type;bool valid=bool(f)&&std::isfinite(candidate.preamp)&&fabs(candidate.preamp)<=24;for(float v:candidate.eq)valid&=std::isfinite(v)&&fabs(v)<=12;for(auto& p:candidate.peq)valid&=std::isfinite(p.hz)&&p.hz>=10&&p.hz<=23520&&std::isfinite(p.db)&&fabs(p.db)<=12&&std::isfinite(p.q)&&p.q>=.1&&p.q<=20&&p.type>=0&&p.type<=2;if(!valid)candidate=Strip{};s.preamp=candidate.preamp;s.eq=candidate.eq;s.peq=candidate.peq;s.graphic=candidate.graphic;s.parametric=candidate.parametric;}}
void selectEndpoint(bool output,int index){
 devices=enumerate();
 std::vector<std::wstring> labels,ids;
#ifdef EQ_BY_APP
 if(output&&index>=3){
  labels.push_back(L"Nenhum / pendente");
  ids.emplace_back();
  for(const auto& capture:devices){
   if(!capture.capture)continue;
   const Endpoint* render=renderForCapture(capture,index);
   if(!render)continue;
   labels.push_back(capture.name);
   ids.push_back(render->id);
  }
 }else
#endif
 {
 labels.push_back(L"Nenhum / pendente");
 ids.emplace_back();
 for(const auto& d:devices){
  const Endpoint* capture=output?busCaptureFor(d,index):nullptr;
  bool suitable=output?busDestination(d,index):
    (index<3?d.capture:(d.eqPair==unsigned(index-2)&&captureFor(d)!=nullptr));
  if(!suitable)continue;
#ifdef EQ_BY_APP
  if(output&&capture&&isCablePlayback(d.id)&&renderForCapture(*capture,index)!=&d)continue;
#endif
  bool used=false;
  for(int c=0;c<Sources;c++)if((output||c!=index)&&connections.input[c]==d.id)used=true;
  for(int b=0;b<Buses;b++)if((!output||b!=index)&&connections.output[b]==d.id)used=true;
  if(used)continue;
  labels.push_back((capture?L"Entrada no aplicativo: "+capture->name:d.name)+L" ["+
   std::to_wstring(d.rate)+L" Hz]"+(d.standard?L" • padrão":L"")+
   (d.communications?L" • comunicação":L""));
  ids.push_back(d.id);
 }
 }
 #ifndef EQ_BY_APP
 if(output&&index>=3&&ids.size()==1&&connections.output[index].empty()){
  notice=L"Par EQ nativo sem entrada de captura ativa.";showVirtualOutputs();return;
 }
 #endif
 if(labels.empty()){
  MessageBoxW(window,L"Nenhum dispositivo de gravação ativo no Windows.",L"Saídas virtuais",MB_OK|MB_ICONINFORMATION);
  return;
 }
 const int n=popup(labels);
 if(n<0||size_t(n)>=ids.size()||ids[n]==(output?connections.output[index]:connections.input[index]))return;
#ifdef EQ_BY_APP
 if(output&&index>=3&&!ids[n].empty()&&sameVirtualDestination(ids[n],connections.output[index==3?4:3])){
  notice=L"Esta captura já está em uso pelo outro bus virtual.";
  InvalidateRect(window,nullptr,FALSE);
  return;
 }
#endif
 if(!output&&index<3&&!ids[n].empty()){
  for(int i=0;i<3;i++)if(i!=index&&connections.input[i]==ids[n]){
   MessageBoxW(window,L"Esse dispositivo já está em outra faixa de entrada.",L"Entrada em uso",MB_OK|MB_ICONINFORMATION);
   return;
  }
 }
 const bool restart=engineRequested;
 audio.stop();engineRequested=false;
 if(output){
  if(index<FirstAppBus){
   busProfile(index,true);
   if(settings.appMonitor.outputBus()==index)settings.appMonitor.stop();
  }
  connections.output[index]=ids[n];
  if(index<FirstAppBus)busProfile(index,false);
 }
 else connections.input[index]=ids[n];
 notice=output&&busCapture(index)?L"Selecione "+busCapture(index)->name+L" como entrada no outro aplicativo.":
  L"Seleção alterada. Inicie o áudio.";
 push();
 if(restart)startAudio();
}
bool bindEqDriver(){
 std::array<const Endpoint*,6> render{};
 for(const auto& d:devices)if(!d.capture&&d.eqPair>=1&&d.eqPair<=render.size()&&captureFor(d)){
  auto& selected=render[d.eqPair-1];
  if(selected){notice=L"Mais de um dispositivo para o mesmo canal do driver EQ.";return false;}
  selected=&d;
 }
 for(const auto* d:render)if(!d){notice=L"Driver EQ indisponível ou com canais desabilitados.";return false;}
 audio.stop();engineRequested=false;
 for(int i=0;i<4;i++)connections.input[3+i]=render[i]->id;
 for(int b=0;b<2;b++)connections.output[3+b]=render[4+b]->id;
 dirty=true;notice=L"Seis canais associados. Selecione EQ Virtual Audio nos aplicativos e inicie o áudio.";
 return true;
}
Connections availableConnections(){
 auto active=connections;
 for(int b=0;b<Buses;b++){
  const auto usable=std::any_of(devices.begin(),devices.end(),[&](const Endpoint& d){
   return d.id==active.output[b]&&busDestination(d,b);
  });
  if(!usable)active.output[b].clear();
 }
#ifdef EQ_BY_APP
 active.allowInternalOnly=true;
 for(int i=3;i<7;i++)active.input[i].clear();
#else
 // The scene stores the device the source app plays into. The mixer reads
 // that device's verified paired capture, so all six channels use our driver.
 for(int i=3;i<7;i++){
  const auto* render=sourceRender(i);
  active.input[i]=render?captureFor(*render)->id:L"";
 }
#endif
 return active;
}
bool startAudio(){
 prepare(settings);
#ifdef EQ_BY_APP
 migrateAppBuses();
 refreshAppBindings();
#endif
 auto active=availableConnections();
 engineRequested=audio.start(active,settingsForAudio());
 if(engineRequested){
  startedConnections=std::move(active);
  notice.clear();
#ifdef EQ_BY_APP
  refreshAppBindings();
#endif
 }
 return engineRequested;
}
bool routesBecameAvailable(const Connections& available){
 for(int b=0;b<Buses;b++)if(!available.output[b].empty()&&available.output[b]!=startedConnections.output[b])return true;
 for(int i=3;i<7;i++)if(!available.input[i].empty()&&available.input[i]!=startedConnections.input[i])return true;
 return false;
}
bool waitingForRoutes(){
 for(int b=0;b<Buses;b++)if(!connections.output[b].empty()&&startedConnections.output[b].empty()){
#ifdef EQ_BY_APP
  if(connections.output[b]==internalBus)continue;
#endif
  return true;
 }
#ifndef EQ_BY_APP
 for(int i=3;i<7;i++)if(!connections.input[i].empty()&&startedConnections.input[i].empty())return true;
#endif
 return false;
}
#ifdef EQ_BY_APP
void maintainServiceRecovery(){
 const auto health=audio.metrics();
 if(audioRepair){
  const auto result=audioRepair->result.load(std::memory_order_acquire);
  if(result!=E_PENDING){
   const auto code=audioRepair->exitCode;
   if(FAILED(result)){
    wchar_t detail[16];swprintf_s(detail,L"0x%08X",unsigned(result));
    recoveryStatus=L"Recuperação automática indisponível ("+std::wstring(detail)+L")";
   }else if(code==0)recoveryStatus=L"Serviço de áudio reiniciado; reconectando dispositivos…";
   else if(code==2)recoveryStatus=L"Recuperação já solicitada nos últimos 10 minutos";
   else recoveryStatus=L"O Windows recusou o reinício do serviço de áudio";
   audioRepair.reset();
  }
 }
 if(health.outputsMask&&recoveryStatus==L"Serviço de áudio reiniciado; reconectando dispositivos…")
  recoveryStatus=L"Áudio recuperado automaticamente";
 if(!audioRepair&&recoverySchedule.ready(GetTickCount64(),engineRequested,health.outputsMask,health.recoveryFaults)){
  recoveryStatus=L"Recuperando o serviço Áudio do Windows…";
  audioRepair=recovery::RequestRepair();
 }
}
#endif
void maintainAudio(){
#ifdef EQ_BY_APP
 maintainServiceRecovery();
#endif
 const bool stopped=engineRequested&&!audio.running()&&!audio.starting();
 if(!devicesChanged&&!stopped&&!(engineRequested&&waitingForRoutes()))return;
 if(devicesChanged&&telemetryRefresh)SetEvent(telemetryRefresh);
 devicesChanged=false;
 devices=enumerate();
#ifdef EQ_BY_APP
 migrateAppBuses();
#endif
 if(settings.appMonitor.source>=FirstAppBus&&!validAppMonitor(settings.appMonitor)){
  settings.appMonitor.stop();push(false);
  notice=L"Escuta desligada. Confira as saídas do fone e dos aplicativos.";
 }
 if(engineRequested&&!audio.starting()&&(stopped||routesBecameAvailable(availableConnections())))startAudio();
 if(window&&!IsIconic(window))InvalidateRect(window,nullptr,FALSE);
}
double response(const Strip& s,double hz){double db=s.preamp,w=6.283185307179586*hz/Rate;for(auto& c:s.coeff){double nr=c.b0+c.b1*cos(w)+c.b2*cos(2*w),ni=-c.b1*sin(w)-c.b2*sin(2*w),dr=1+c.a1*cos(w)+c.a2*cos(2*w),di=-c.a1*sin(w)-c.a2*sin(2*w);db+=10*log10(std::max(1e-20,(nr*nr+ni*ni)/(dr*dr+di*di)));}return db;}
#include "eq_editor.inl"
#ifdef EQ_EDITOR_SELFTEST
#include "../tests/editor_selftest.inl"
#endif
void action(Hit h){if(fileBusy){notice=L"Carregando WAV em segundo plano…";return;}bool modified=false;auto& s=strip(std::clamp(h.index,0,Sources+Buses-1));switch(h.action){
 case 1:case 6:{
  const int choice=popup({L"Salvar cena como…",L"Abrir cena…",L"Configurações de som do Windows"});
  if(choice==0){
   const auto path=fileDialog(true,sceneFilter,sceneExtension);
   if(!path.empty()){
    const auto previous=scene;
    scene=path.substr(path.find_last_of(L"\\/")+1);
    if(save(path)){
     namedScenePath=path;
     if(!saveLastScene())dirty=true;
    }else scene=previous;
   }
  }else if(choice==1){
   const auto path=fileDialog(false,sceneFilter,sceneExtension);
   if(!path.empty()){
    if(!load(path))MessageBoxW(window,L"Cena inválida; configuração preservada",L"EQ",MB_OK|MB_ICONERROR);
    else {
     devices=enumerate();
     startAudio();
     if(!saveLastScene())dirty=true;
    }
   }
  }else if(choice==2)ShellExecuteW(window,L"open",L"ms-settings:apps-volume",nullptr,nullptr,SW_SHOWNORMAL);
 break;}
 case 2:saveCurrentScene();break;
 case 3:if(microphones>=3){notice=L"Limite: 3 microfones";break;}else {int i=microphones;selectEndpoint(false,i);if(!connections.input[i].empty()){names[i]=L"MIC "+std::to_wstring(i+1);settings.source[i].monitor=false;settings.source[i].send[3]=true;microphones++;modified=true;}break;}
 case 4:if(engineRequested){engineRequested=false;audio.stop();notice=L"Motor parado pelo usuário";}else {devices=enumerate();startAudio();}break;
#ifdef EQ_BY_APP
 case 5:devices=enumerate();migrateAppBuses();refreshAppBindings();notice=L"Lista de dispositivos atualizada.";break;
 case 36:openVolumeMixer();break;
 case 37:{
  const int selected=popup({L"A1",L"A2",L"A3",L"B1",L"B2"});
  if(selected>=0&&selected<Buses&&selected!=spectrumBus){
   spectrumBus=selected;clearSpectrum();audio.setSpectrumBus(selected);
  }
  break;
 }
#else
 case 34:devices=enumerate();showVirtualOutputs();break;
 case 5:{int n=popup({L"Atualizar inventário",L"Associar driver EQ",L"Como usar as saídas virtuais"});if(n>=0){devices=enumerate();if(n==1)bindEqDriver();else if(n==2)showVirtualOutputs();else notice=L"Inventário atualizado.";}break;}
#endif
 case 7:{std::wstring body=endpointDetails();{std::lock_guard<std::mutex> lock(telemetryMutex);body+=L"\nProvedor específico USB MCHOSE V9 Pro 2 (3837:6011)\n"+telemetry.status+L"\nFone firmware: "+(telemetry.headsetFirmware.empty()?L"indisponível":telemetry.headsetFirmware)+L"\nReceptor firmware: "+(telemetry.dongleFirmware.empty()?L"indisponível":telemetry.dongleFirmware)+L"\nÚltima consulta: "+telemetryTime+L"\n\nRádio do headset: RSSI / perda / latência indisponíveis.\nBluetooth: codec ativo, versão e bateria não implementados.\n\nRede do computador (separada do headset)\n"+wifi;}MessageBoxW(window,body.c_str(),L"Conexão • dados reais",MB_OK);break;}
 case 8:{auto m=audio.metrics();auto body=audio.status()+L"\nBlocos DSP: "+std::to_wstring(m.blocks)+L"\nMaior DSP observado: "+num(float(m.dspUs),2)+L" µs\nFIFO faltas (frames): "+std::to_wstring(m.underruns)+L"\nFIFO excessos (frames): "+std::to_wstring(m.overruns)+L"\nFlags WASAPI de descontinuidade (total): "+std::to_wstring(m.discontinuities)+L"\nFlags depois do primeiro pacote: "+std::to_wstring(m.runtimeDiscontinuities)+L"\nMáscara de entradas com flag inicial: "+std::to_wstring(m.startupDiscontinuityMask)+L"\n\n"
#ifdef EQ_BY_APP
 L"Backend WASAPI: captura por árvore de processos.\nTentativas de reconectar dispositivos: "+std::to_wstring(m.endpointRetries)
#else
 L"Backend WASAPI: usa 4 endpoints de reprodução independentes e 2 pares virtuais para B1/B2. Os cabos devem estar instalados e associados.\nCompensação linear de relógio e reconexão por identidade implementadas; validação prolongada pendente.\nValores não medem latência até o ouvido."
#endif
 ;
#ifdef EQ_BY_APP
 if(!recoveryStatus.empty())body+=L"\n"+recoveryStatus;
 for(int b=0;b<Buses;b++){
  if(connections.output[b].empty())continue;
  body+=L"\n"+std::wstring(busName[b])+L" · ";
  if(connections.output[b]==internalBus){body+=L"Gravador interno";continue;}
  body+=endpointName(connections.output[b])+L" · "+
   (m.outputsMask&(1u<<b)?std::to_wstring(m.renderedFrames[b])+L" frames enviados":L"sem reprodução ativa");
  if(const auto* capture=busCapture(b))body+=L"\n  Entrada no aplicativo: "+capture->name;
 }
 if(!cablePlaybackWarning.empty())body+=L"\n\n"+cablePlaybackWarning+
  L"\nUse o Mixer do Windows para mover a reprodução. Use CABLE Output como entrada do aplicativo receptor.";
#endif
 MessageBoxW(window,body.c_str(),L"Diagnóstico",MB_OK);break;}
 case 9:{auto path=fileDialog(false,L"WAV estéreo 48 kHz\0*.wav\0\0",L"wav");if(!path.empty()){settings.source[7].send[0]=true;push();fileBusy=true;notice=L"Carregando WAV em segundo plano…";fileThread=std::thread([path]{bool ok=false;try{ok=audio.play(path);}catch(...){ok=false;}PostMessageW(window,WM_APP+2,ok?1:0,0);});}break;}
 #ifndef EQ_BY_APP
 case 10:
 MessageBoxW(window,L"Ctrl+S salva a cena. Ctrl+M silencia os microfones.\nUse A1–A3 para ouvir em saídas físicas e B1/B2 para enviar a outros aplicativos.",L"Ajuda e atalhos",MB_OK);break;
#endif
 case 11:s.enabled=!s.enabled;modified=true;break;
 case 12:
#ifdef EQ_BY_APP
  if(h.index>=3&&h.index<7){selectApp(h.index);break;}
#endif
  if(h.index!=7)selectEndpoint(false,h.index);break;
 case 13:{int n=popup({L"Plano",L"Voz",L"Música",L"Filmes",L"Jogos",L"Salvar preset atual…",L"Carregar preset…"});if(n>=0&&n<5)applyPreset(h.index,n);if(n>=5){auto path=fileDialog(n==5,L"Preset EQ\0*.eqpreset\0\0",L"eqpreset");if(!path.empty()){bool ok=n==5?saveEffectPreset(path,s):loadEffectPreset(path,s);if(ok){auto label=path.substr(path.find_last_of(L"\\/")+1);auto dot=label.find_last_of(L'.');if(dot!=std::wstring::npos)label.resize(dot);if(label.size()>128)label.resize(128);customPresetNames[h.index]=label;presets[h.index]=5;modified=true;notice=n==5?L"Preset salvo somente para esta faixa":L"Preset aplicado somente a esta faixa; roteamento preservado";}else notice=L"Preset inválido ou falha de arquivo; configuração preservada";}}break;}
 case 14:case 21:openEditor(h.index);break;
 case 15:{
  const auto level=recentVoiceLevel[h.index];
  const int choice=popup({L"Desligado (1:1)",L"Leve (2:1, −24 dB)",L"Médio (3:1, −30 dB)",L"Forte (4:1, −36 dB)",L"Ajustar à voz (fale antes de clicar)"});
  if(choice==4){
   if(!audio.running()||!(metrics.inputsMask&(1u<<h.index))||level<=-54.f){notice=L"Fale no microfone com o áudio ligado e abra Comp novamente.";break;}
   s.compressor=3.f;
   s.mic[CompThreshold]=std::clamp(std::round(level-9.f),-60.f,0.f);
   modified=true;
   break;
  }
  if(choice<0)break;
  s.compressor=float(choice+1);
  if(choice>0)s.mic[CompThreshold]=-18.f-6.f*choice;
  modified=true;
  break;
 }
 case 16:s.gate=s.gate>=-20?-80:s.gate+10;modified=true;break;
 case 17:if(!s.monitor&&MessageBoxW(window,L"Ativar monitoramento do microfone? O atraso depende do caminho de áudio e não foi medido.",L"Monitoramento",MB_YESNO|MB_ICONINFORMATION)!=IDYES)break;s.monitor=!s.monitor;modified=true;break;
 case 18:{
  if(dirty&&MessageBoxW(window,L"Remover a entrada e perder os ajustes ainda não salvos nesta cena?",L"Remover microfone",MB_YESNO|MB_ICONQUESTION)!=IDYES)break;
  if(settings.appMonitor.a1Mic==h.index)settings.appMonitor.stop();
  else if(settings.appMonitor.a1Mic>h.index)--settings.appMonitor.a1Mic;
  for(int i=h.index;i<microphones-1;i++){
   settings.source[i]=settings.source[i+1];connections.input[i]=connections.input[i+1];names[i]=names[i+1];
   presets[i]=presets[i+1];customPresetNames[i]=customPresetNames[i+1];channelColors[i]=channelColors[i+1];
  }
  microphones--;connections.input[microphones].clear();settings.source[microphones]=Strip{};
  presets[microphones]=0;customPresetNames[microphones].clear();channelColors[microphones]=0;
  if(engineRequested)startAudio();modified=true;break;
 }
 case 19:s.pan=s.pan>=1?-1:s.pan+.25f;modified=true;break;case 22:s.bypass=!s.bypass;modified=true;break;case 23:
 if(isReturnRoute(h.index,h.value)){
  MessageBoxW(window,L"Esta faixa já recebe áudio desse destino. Para evitar realimentação, envie outra fonte para o bus ou escolha outro destino.",L"Retorno bloqueado",MB_OK|MB_ICONINFORMATION);
  break;
 }
 if(isDirectAppRoute(h.index,h.value)&&!s.send[h.value]){
  MessageBoxW(window,L"O aplicativo já toca neste destino pelo Windows. Para ouvir a mixagem processada pelo EQ sem duplicação, escolha outra saída para o aplicativo no Mixer do Windows.",L"Envio duplicado",MB_OK|MB_ICONINFORMATION);
 }
#ifndef EQ_BY_APP
 if(h.index==4&&h.value==3&&!s.send[3]&&MessageBoxW(window,L"Enviar Discord recebido ao bus de chamada B1 pode causar eco. Ativar explicitamente?",L"Mix-minus",MB_YESNO|MB_ICONWARNING)!=IDYES)break;
#endif
 s.send[h.value]=!s.send[h.value];modified=true;break;
 case 24:s.mono=!s.mono;modified=true;break;case 25:s.solo=!s.solo;modified=true;break;case 26:s.mute=!s.mute;modified=true;break;case 27:selectEndpoint(true,h.index);break;
 case 28:settings.recordBus=(settings.recordBus+1)%5;break;case 29:{auto path=fileDialog(true,L"WAV float estéreo\0*.wav\0\0",L"wav");if(!path.empty()){recording=audio.record(path,settings.recordBus);recordStart=std::chrono::steady_clock::now();if(!recording)notice=L"Gravação exige motor ativo e arquivo gravável";}break;}
 case 30:audio.stopRecord();recording=false;break;case 31:audio.stopPlay();break;case 32:scroll+=h.value;break;
 case ListenAppBusAction:{
  auto& monitor=settings.appMonitor;
  if(monitor.source==h.index){monitor.stop();notice=L"Escuta dos aplicativos desligada.";break;}
  if(!canMonitorOn(monitor.destination)){
   notice=L"Configure um fone em A1–A3 e selecione essa saída para escuta.";
   break;
  }
  monitor.a1Mic=-1;
  monitor.source=h.index;
  notice=std::wstring(L"Escuta de ")+busName[monitor.source]+L" em "+busName[monitor.destination]+L".";
  break;
 }
#ifdef EQ_BY_APP
 case ListenMicOnA1Action:{
  auto& monitor=settings.appMonitor;
  if(s.send[0]||monitor.a1Mic==h.index){
   if(monitor.a1Mic==h.index)monitor.stop();
   modified=s.send[0];
   s.send[0]=false;
   notice=L"Retorno desta faixa desligado no A1.";
   break;
  }
  if(!canMonitorOn(0)){notice=L"Configure um fone físico no A1 para ouvir a saída dos aplicativos.";break;}
  std::vector<int> buses;
  std::vector<std::wstring> labels;
  for(int bus=FirstAppBus;bus<Buses;bus++){
   auto candidate=monitor;
   candidate.a1Mic=h.index;
   candidate.source=bus;
   if(!validAppMonitor(candidate))continue;
   buses.push_back(bus);
   labels.push_back(std::wstring(L"Ouvir ")+busName[bus]+L" no A1");
  }
  if(buses.empty()){notice=L"Ligue B1 ou B2 nesta faixa e selecione um cabo para essa saída.";break;}
  const int choice=buses.size()==1?0:popup(labels);
  if(choice<0)break;
  monitor.source=buses[choice];
  monitor.a1Mic=h.index;
  notice=std::wstring(L"Escuta de ")+busName[monitor.source]+L" junto com o A1.";
  break;
 }
#endif
 case AppMonitorOptionsAction:{
  auto& monitor=settings.appMonitor;
  constexpr std::array<float,6> levels{-30.f,-24.f,-18.f,-12.f,-6.f,0.f};
  std::vector<std::wstring> labels;
  for(int b=0;b<FirstAppBus;b++){
   std::wstring label=std::wstring(b==monitor.outputBus()?L"✓ Fone em ":L"Fone em ")+busName[b];
   label+=canMonitorOn(b)?L" · "+shortEndpoint(connections.output[b]):L" · configure uma saída física";
   labels.push_back(std::move(label));
  }
  for(float level:levels)
   labels.push_back(std::wstring(level==monitor.db?L"✓ Volume da escuta ":L"Volume da escuta ")+num(level,0)+L" dB");
  const int choice=popup(labels);
  if(choice<0)break;
  if(choice>=FirstAppBus){
   monitor.db=levels[size_t(choice-FirstAppBus)];break;
  }
  if(canMonitorOn(choice)){
   monitor.destination=choice;
   if(choice!=0)monitor.a1Mic=-1;
  }
  else notice=L"Escolha primeiro uma saída física em A1–A3.";
  break;
 }
 case 33:{
  std::vector<std::wstring> labels{L"Conexão e periféricos",L"Diagnóstico de áudio",L"Abrir WAV"};
  std::vector<int> commands{7,8,9};
#ifndef EQ_BY_APP
  labels.push_back(L"Ajuda e atalhos");
  commands.push_back(10);
#endif
  const bool startup=startsWithWindows();
  labels.push_back(startup?L"✓ Iniciar com o Windows":L"Iniciar com o Windows");
  labels.push_back(minimizeOnClose?L"✓ Minimizar ao clicar no X":L"Minimizar ao clicar no X");
  labels.push_back(L"Sair");
  const int choice=popup(labels);
  if(choice<0)return;
  const auto index=size_t(choice);
  if(index<commands.size())action({{},commands[index],0,0});
  else if(index==commands.size()){
   if(setStartsWithWindows(!startup)==ERROR_SUCCESS)
    notice=startup?L"Inicialização com o Windows desativada.":L"O EQ vai abrir quando você entrar no Windows.";
   else notice=L"Não foi possível alterar a inicialização com o Windows.";
  }else if(index==commands.size()+1)toggleMinimizeOnClose();
  else if(index==commands.size()+2){DestroyWindow(window);return;}
  InvalidateRect(window,nullptr,FALSE);
  return;
 }
 }push(modified);}
LRESULT CALLBACK wndProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
#ifdef EQ_BY_APP
 static const UINT upgradeClose=RegisterWindowMessageW(L"EQPorApp.SaveAndCloseForUpgrade");
 if(upgradeClose&&msg==upgradeClose){
  if(!fileBusy&&(!dirty||saveLastScene()))DestroyWindow(h);
  else InvalidateRect(h,nullptr,FALSE);
  return 0;
 }
#endif
 switch(msg){
 case WM_CLOSE:if(minimizeOnClose){ShowWindow(h,SW_MINIMIZE);return 0;}break;
#ifndef EQ_BY_APP
 case WM_GETMINMAXINFO:{auto info=reinterpret_cast<MINMAXINFO*>(lp);info->ptMinTrackSize={1280,740};return 0;}
#endif
 case WM_PAINT:{PAINTSTRUCT p;BeginPaint(h,&p);draw(p.rcPaint);EndPaint(h,&p);return 0;}
 case WM_SIZE:if(target)target->Resize(D2D1::SizeU(LOWORD(lp),HIWORD(lp)));if(wp==SIZE_MINIMIZED)KillTimer(h,1);else SetTimer(h,1,40,nullptr);InvalidateRect(h,nullptr,FALSE);return 0;
 case WM_TIMER:{
#ifdef EQ_BY_APP
 if(wp==3){
  if(!fileBusy){
   metrics=audio.metrics();
   pollAppInventory();
   if(!IsIconic(h))InvalidateRect(h,nullptr,FALSE);
  }
  return 0;
 }
#endif
 if(wp==2){if(!fileBusy)maintainAudio();return 0;}static int idle=0;static bool wasRunning=false;static unsigned mask=0;metrics=audio.metrics();updateVoiceLevel();if(recording&&!audio.isRecording()){recording=false;notice=L"Gravação encerrada; confira o estado do motor e o arquivo";InvalidateRect(h,nullptr,FALSE);}RECT rc;GetClientRect(h,&rc);
#ifdef EQ_BY_APP
 if(updateSpectrum()){RECT chart{LONG(1258*sx),LONG(273*sy),rc.right,LONG(408*sy)};InvalidateRect(h,&chart,FALSE);}
#endif
 bool running=audio.running();const unsigned deviceMask=metrics.inputsMask|(metrics.outputsMask<<Sources);if(running!=wasRunning||mask!=deviceMask){wasRunning=running;mask=deviceMask;InvalidateRect(h,nullptr,FALSE);}if(running){RECT changed{0,LONG(475*sy),rc.right,LONG(825*sy)};InvalidateRect(h,&changed,FALSE);}if(++idle>=25){idle=0;RECT footer{0,LONG(831*sy),rc.right,rc.bottom};InvalidateRect(h,&footer,FALSE);if(recording){RECT recorder{LONG(1258*sx),LONG(214*sy),rc.right,LONG(402*sy)};InvalidateRect(h,&recorder,FALSE);}}return 0;}
 case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:{
  if(fileBusy)return 0;
  const float x=GET_X_LPARAM(lp)/sx,y=GET_Y_LPARAM(lp)/sy;
  for(int i=int(hits.size())-1;i>=0;i--){
   const auto a=hits[i];
   if(x<a.r.left||x>a.r.right||y<a.r.top||y>a.r.bottom)continue;
   if(a.action!=20)action(a);
   else if(msg==WM_LBUTTONDBLCLK){
    drag=-1;
    strip(a.index).db=0.f;
    push();
   }else{
    drag=i;SetCapture(h);SendMessageW(h,WM_MOUSEMOVE,wp,lp);
   }
   break;
  }
  return 0;
 }
 case WM_MOUSEMOVE:if(fileBusy)return 0;if(drag>=0&&drag<int(hits.size())){auto a=hits[drag];float y=GET_Y_LPARAM(lp)/sy;strip(a.index).db=std::clamp(12-(y-a.r.top)/(a.r.bottom-a.r.top)*72,-60.f,12.f);push();}return 0;
 case WM_LBUTTONUP:drag=-1;ReleaseCapture();return 0;
#ifdef EQ_BY_APP
 case WM_RBUTTONUP:{
  if(fileBusy)return 0;
  const float x=GET_X_LPARAM(lp)/sx,y=GET_Y_LPARAM(lp)/sy;
  for(const auto hit:hits){
   if(hit.action!=ListenMicOnA1Action||x<hit.r.left||x>hit.r.right||y<hit.r.top||y>hit.r.bottom)continue;
   const bool sent=settings.source[hit.index].send[0];
   if(popup({sent?L"Desativar envio direto para A1":L"Ativar envio direto para A1"})==0)
    action({{},23,hit.index,0});
   break;
  }
  return 0;
 }
#endif
 case WM_MOUSEWHEEL:{if(fileBusy)return 0;POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(h,&p);float x=p.x/sx,y=p.y/sy;for(auto a:hits)if(x>=a.r.left&&x<=a.r.right&&y>=a.r.top&&y<=a.r.bottom){float delta=GET_WHEEL_DELTA_WPARAM(wp)>0?1.f:-1.f;if(a.action==21){strip(a.index).eq[a.value]=std::clamp(strip(a.index).eq[a.value]+delta,-12.f,12.f);presets[a.index]=5;customPresetNames[a.index].clear();push();return 0;}if(a.action==19){strip(a.index).pan=std::clamp(strip(a.index).pan+delta*.05f,-1.f,1.f);push();return 0;}}scroll+=GET_WHEEL_DELTA_WPARAM(wp)>0?-1:1;InvalidateRect(h,nullptr,FALSE);return 0;}
 case WM_KEYDOWN:if(fileBusy)return 0;if(GetKeyState(VK_CONTROL)&0x8000){if(wp=='S')saveCurrentScene();if(wp=='M'){bool mute=!settings.source[0].mute;for(int i=0;i<microphones;i++)settings.source[i].mute=mute;push();}if(wp>='1'&&wp<='5')applyPreset(3,int(wp-'1'));}return 0;
 case WM_HOTKEY:if(fileBusy)return 0;if(wp==100){bool mute=!settings.source[0].mute;for(int i=0;i<microphones;i++)settings.source[i].mute=mute;push();}if(wp>=101&&wp<=105)applyPreset(3,int(wp-101));return 0;
 case WM_APP+2:if(fileThread.joinable())fileThread.join();fileBusy=false;notice=wp?L"WAV carregado no canal PLAYER":L"WAV incompatível ou falha de leitura";recording=false;push();return 0;
 case WM_DEVICECHANGE:case WM_APP+1:devicesChanged=true;return 0;
 case WM_DESTROY:if(fileThread.joinable()){CancelSynchronousIo(fileThread.native_handle());fileThread.join();}for(int k=100;k<=105;k++)UnregisterHotKey(h,k);for(int b=0;b<3;b++)busProfile(b,true);if(dirty)saveLastScene();audio.stop();SetEvent(telemetryStop);PostQuitMessage(0);return 0;
 }return DefWindowProcW(h,msg,wp,lp);}
std::string utf8(const std::wstring& s){int n=WideCharToMultiByte(CP_UTF8,0,s.c_str(),int(s.size()),nullptr,0,nullptr,nullptr);std::string o(n,0);WideCharToMultiByte(CP_UTF8,0,s.c_str(),int(s.size()),o.data(),n,nullptr,nullptr);return o;}
void jsonString(std::ostream& f,const std::wstring& s){f<<'"';for(char c:utf8(s)){if(c=='"'||c=='\\')f<<'\\';if(static_cast<unsigned char>(c)>=32)f<<c;}f<<'"';}
std::wstring executableVersion(){
 wchar_t path[32768]{};
 const DWORD length=GetModuleFileNameW(nullptr,path,DWORD(std::size(path)));
 if(length&&length<std::size(path)){
  DWORD ignored=0;
  std::vector<BYTE> bytes(GetFileVersionInfoSizeW(path,&ignored));
  LPVOID value=nullptr;UINT size=0;
  if(!bytes.empty()&&GetFileVersionInfoW(path,0,DWORD(bytes.size()),bytes.data())&&
     VerQueryValueW(bytes.data(),L"\\",&value,&size)&&size>=sizeof(VS_FIXEDFILEINFO)){
   const auto* v=static_cast<const VS_FIXEDFILEINFO*>(value);
   return std::to_wstring(HIWORD(v->dwProductVersionMS))+L"."+
    std::to_wstring(LOWORD(v->dwProductVersionMS))+L"."+std::to_wstring(HIWORD(v->dwProductVersionLS));
  }
 }
 const std::string release=EQ_VERSION_STRING;
 return {release.begin(),release.end()};
}
}
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,LPWSTR command,int show){
 instance=inst;CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
#ifdef EQ_BY_APP
 if(wcscmp(command,L"--check-recovery")==0){
  const auto result=recovery::CheckTask();
  CoUninitialize();
  return result;
 }
#endif
 devices=enumerate();
 if(wcsstr(command,L"--selftest-scenes")){
#ifdef EQ_BY_APP
  const std::wstring testDir=L"validation/por-app-scenes/";
#else
  const std::wstring testDir=L"validation/";
#endif
  CreateDirectoryW(testDir.c_str(),nullptr);
  home=testDir+L"profile-test";CreateDirectoryW(home.c_str(),nullptr);microphones=2;scene=L"Cena música ç 你好";names[0]=L"Microfone ç";connections.input[0]=L"ausente-id-preservado";connections.output[0]=L"fone-um";settings.source[0].mic[NoiseReduction]=12;settings.source[0].mic[CompAttack]=7;settings.source[3].eq[5]=6;settings.source[4].eq[5]=-3;settings.bus[0].eq[2]=4;channelColors[3]=3;customPresetNames[3]=L"Música personalizada ç";presets[3]=5;prepare(settings);
#ifdef EQ_BY_APP
  connections.input[3]=L"exe:C:/Apps/Spotify.exe";appLabels[0]=L"Spotify";silentOutput=L"hdmi-silencioso";
  settings.source[SystemSource].eq[5]=3;
  settings.source[SystemSource].send[2]=true;
#endif
  settings.appMonitor={FirstAppBus,1,-6.f};
  save(testDir+L"roundtrip.eqscene");bool ok=load(testDir+L"roundtrip.eqscene")&&settings.source[0].mic[NoiseReduction]==12&&settings.source[0].mic[CompAttack]==7&&microphones==2&&scene==L"Cena música ç 你好"&&names[0]==L"Microfone ç"&&connections.input[0]==L"ausente-id-preservado"&&settings.source[3].eq[5]==6&&settings.source[4].eq[5]==-3&&!settings.source[0].monitor&&channelColors[3]==3&&customPresetNames[3]==L"Música personalizada ç";
  ok&=settings.appMonitor.source==-1&&settings.appMonitor.destination==0&&settings.appMonitor.db==-18.f;
#ifdef EQ_BY_APP
  recovery::Schedule schedule;
  ok &= !schedule.ready(1000,true,0,1) && !schedule.ready(2000,true,0,2) &&
    !schedule.ready(13000,true,0,2) && !schedule.ready(14000,true,1,2) &&
    !schedule.ready(15000,true,0,2) && !schedule.ready(26000,false,0,2) &&
    !schedule.ready(27000,true,0,2) && schedule.ready(39000,true,0,2) &&
    !schedule.ready(41000,true,0,2) && !schedule.ready(39000+recovery::cooldownMs-1,true,0,2) &&
    schedule.ready(39000+recovery::cooldownMs,true,0,2);
  ok&=connections.input[3]==L"exe:C:/Apps/Spotify.exe"&&appLabels[0]==L"Spotify"&&
      silentOutput==L"hdmi-silencioso"&&appBindings[0].pid==0;
  ok&=settings.source[SystemSource].eq[5]==3&&settings.source[SystemSource].send[2];
  save(testDir+L"legacy-system.eqscene",3);
  ok&=load(testDir+L"legacy-system.eqscene")&&settings.source[SystemSource].send[0]&&
      !settings.source[SystemSource].send[2]&&settings.source[SystemSource].eq[5]==0&&settings.bus[0].eq[2]==4;
  AppInventory fake;
  fake.processes={{101,{101,0,1,L"Browser.exe",L"browser"}},
                  {102,{102,101,2,L"Browser.exe",L"browser"}},
                  {103,{103,0,3,L"Game.exe",L"game"}}};
  fake.sessions={{102,L"sink",true,false,true},{103,L"sink",true,false,true}};
  auto targets=automaticSystemProcesses(fake,{},{});
  ok&=targets[0]==101&&targets[1]==103;
  targets=automaticSystemProcesses(fake,{101},targets);
  ok&=targets[0]==0&&targets[1]==103;
  targets=automaticSystemProcesses(fake,{},targets);
  ok&=targets[0]==101&&targets[1]==103;
#endif
  const auto actualDevices=devices;
  const auto testOutputs=connections.output;
  auto endpoint=[](const wchar_t* id,unsigned pair=0,bool capture=false){
   Endpoint d;d.id=id;d.eqPair=pair;d.capture=capture;return d;
  };
  devices={endpoint(L"physical"),endpoint(L"a1",7),endpoint(L"a1-in",7,true),
           endpoint(L"b1",5),endpoint(L"b1-in",5,true),
           endpoint(L"b2",6),endpoint(L"b2-in",6,true)};
  connections.output[0]=L"physical";
  connections.output[1]=L"a1";
  ok&=canMonitorOn(0)&&!canMonitorOn(1)&&!canMonitorOn(2);
  action({{},ListenAppBusAction,FirstAppBus,0});
  ok&=settingsForAudio().appMonitor.source==FirstAppBus;
  action({{},ListenAppBusAction,FirstAppBus+1,0});
  ok&=settingsForAudio().appMonitor.source==FirstAppBus+1;
  action({{},ListenAppBusAction,FirstAppBus+1,0});
  ok&=settingsForAudio().appMonitor.source==-1;
#ifdef EQ_BY_APP
  const auto originalSends=settings.source[0].send;
  const auto originalOutputB1=connections.output[FirstAppBus];
  const auto originalOutputB2=connections.output[FirstAppBus+1];
  connections.output[FirstAppBus]=L"b1";
  connections.output[FirstAppBus+1]=L"b2";
  settings.appMonitor.destination=2;
  settings.appMonitor.db=-12.f;
  settings.source[0].send={false,false,false,true,false};
  const auto shortcutSends=settings.source[0].send;
  action({{},ListenMicOnA1Action,0,0});
  auto monitored=settingsForAudio().appMonitor;
  ok&=monitored.source==FirstAppBus&&monitored.a1Mic==0&&monitored.outputBus()==0&&monitored.db==-12.f;
  action({{},ListenMicOnA1Action,0,0});
  ok&=settings.appMonitor.source==-1&&settings.appMonitor.a1Mic==-1&&settings.appMonitor.destination==2&&settings.appMonitor.db==-12.f;
  ok&=settings.source[0].send==shortcutSends;
  settings.source[0].send[0]=true;
  action({{},ListenMicOnA1Action,0,0});
  ok&=settings.source[0].send==shortcutSends&&settingsForAudio().appMonitor.source==-1;
  action({{},ListenMicOnA1Action,0,0});
  settings.source[0].send[0]=true;
  action({{},ListenMicOnA1Action,0,0});
  ok&=settings.source[0].send==shortcutSends&&settingsForAudio().appMonitor.source==-1;
  settings.source[0].send={false,false,false,false,true};
  action({{},ListenMicOnA1Action,0,0});
  ok&=settingsForAudio().appMonitor.source==FirstAppBus+1;
  settings.source[0].send[FirstAppBus+1]=false;
  push(false);
  ok&=settings.appMonitor.source==-1&&settings.appMonitor.a1Mic==-1;
  action({{},ListenMicOnA1Action,0,0});
  ok&=settings.appMonitor.source==-1;
  settings.appMonitor={};
  settings.source[0].send=originalSends;
  connections.output[FirstAppBus]=originalOutputB1;
  connections.output[FirstAppBus+1]=originalOutputB2;
#endif
  action({{},ListenAppBusAction,FirstAppBus,0});
  connections.output[FirstAppBus]=connections.output[0];
  ok&=!canMonitorOn(0)&&settingsForAudio().appMonitor.source==-1;
  settings.appMonitor={};
  connections.output=testOutputs;
  ok&=busDestination(devices[0],0)&&
      !busDestination(devices[1],1)&&!busDestination(devices[2],0);
#ifdef EQ_BY_APP
  ok&=!busDestination(devices[1],0)&&busDestination(devices[0],3);
#else
  ok&=busDestination(devices[1],0)&&!busDestination(devices[0],3);
#endif
  devices.push_back(endpoint(L"a1-in-duplicate",7,true));
  ok&=!busDestination(devices[1],0);
  devices.pop_back();
#ifdef EQ_BY_APP
  auto vb=[](Endpoint d,const wchar_t* name){d.name=name;return d;};
  devices.push_back(vb(endpoint(L"cable-a"),L"CABLE-A Input (VB-Audio Cable A)"));
  devices.push_back(vb(endpoint(L"cable-a-out",0,true),L"CABLE-A Output (2- VB-Audio Cable A)"));
  devices.push_back(vb(endpoint(L"cable-b"),L"CABLE-B Input (VB-Audio Cable B)"));
  const auto cableBOutput=vb(endpoint(L"cable-b-out",0,true),L"CABLE-B Output (VB-Audio CABLE-B)");
  devices.push_back(vb(endpoint(L"cable-basic"),L"CABLE Input (VB-Audio Virtual Cable)"));
  devices.push_back(vb(endpoint(L"cable-basic-out",0,true),L"CABLE Output (VB-Audio Virtual Cable)"));
  ok&=busDestination(devices[10],3)&&busDestination(devices[10],4);
  ok&=busDestination(devices[10],1)&&busCaptureFor(devices[10],1)==&devices[11];
  ok&=busDestination(devices[3],3)&&busDestination(devices[7],4);
  devices.push_back(vb(endpoint(L"vm-aux"),L"voice meeter aux (VB-Audio Voicemeeter VAIO)"));
  devices.push_back(vb(endpoint(L"vm-b2",0,true),L"Voicemeeter Out B2 (VB-Audio Voicemeeter VAIO)"));
  ok&=busCaptureFor(devices[12],3)==&devices[13]&&busCaptureFor(devices[12],4)==&devices[13];
  devices.push_back(vb(endpoint(L"vm-vaio"),L"Voicemeeter Input (VB-Audio Voicemeeter VAIO)"));
  devices.push_back(vb(endpoint(L"vm-b1",0,true),L"Voicemeeter Out B1 (VB-Audio Voicemeeter VAIO)"));
  connections.output[3]=connections.output[4]=L"vm-vaio";
  migrateAppBuses();
  ok&=connections.output[3]==L"vm-vaio"&&connections.output[4]==L"vm-aux";
  connections.output[3]=L"old-vac-id";
  connections.output[4]=internalBus;
  migrateAppBuses();
  ok&=connections.output[3]==L"old-vac-id"&&connections.output[4]==internalBus;
  connections.output[4].clear();
  migrateAppBuses();
  ok&=connections.output[4].empty();
  devices.push_back(cableBOutput);
  migrateAppBuses();
  ok&=connections.output[3]==L"old-vac-id"&&connections.output[4].empty();
  connections.output[3]=L"cable-a";
  connections.output[4]=L"cable-b";
  startedConnections=availableConnections();
  ok&=!routesBecameAvailable(startedConnections)&&startedConnections.output[4]==L"cable-b";
  devices.pop_back();
  // B can render to a standalone endpoint, even when another app consumes it.
  devices.erase(std::remove_if(devices.begin(),devices.end(),[](const Endpoint& d){return d.id==L"cable-b";}),devices.end());
  const auto absent=availableConnections();
  ok&=absent.output[4].empty()&&!routesBecameAvailable(absent)&&connections.output[4]==L"cable-b";
  startedConnections=absent;
  devices.push_back(vb(endpoint(L"cable-b"),L"CABLE-B Input (VB-Audio Cable B)"));
  ok&=waitingForRoutes()&&routesBecameAvailable(availableConnections());
  // Keep the original ordering for the VB-CABLE pairing checks below.
  auto cableBRender=devices.back();devices.pop_back();devices.insert(devices.begin()+9,cableBRender);
  devices.push_back(cableBOutput);
  devices.push_back(vb(endpoint(L"cable-16ch"),L"CABLE In 16ch (VB-Audio Virtual Cable)"));
  ok&=busCaptureFor(devices.back(),3)==&devices[11]&&renderForCapture(devices[11],3)==&devices[10];
  ok&=isCablePlayback(L"cable-16ch")&&!isCablePlayback(L"cable-basic-out");
  ok&=sameVirtualDestination(L"cable-basic",L"cable-basic");
  ok&=sameVirtualDestination(L"cable-16ch",L"cable-basic");
  ok&=sameVirtualDestination(L"cable-basic",L"cable-16ch");
  ok&=!sameVirtualDestination(L"vm-aux",L"cable-basic");
  devices.erase(devices.begin()+10);
  ok&=renderForCapture(devices[10],3)==&devices.back();
  const auto savedRoutes=settings.source[3].send;
  settings.source[3].send[3]=settings.source[3].send[4]=true;
  directAppBuses[0]=1u<<3;
  const auto effective=settingsForAudio();
  ok&=!effective.source[3].send[3]&&effective.source[3].send[4]&&settings.source[3].send[3];
  directAppBuses={};
  ok&=settingsForAudio().source[3].send[3];
  settings.source[3].send=savedRoutes;
#endif
  connections.output=testOutputs;
  devices=actualDevices;
  const auto named=testDir+L"named.eqscene";
  namedScenePath=named;
  ok&=save(named)&&saveLastScene();
  connections.output[0]=L"changed";
  ok&=load(lastScenePath(),true)&&namedScenePath==named&&connections.output[0]==testOutputs[0];
  connections.output[0]=L"saved-by-button";
  saveCurrentScene();
  ok&=load(named)&&connections.output[0]==L"saved-by-button";
  connections.output=testOutputs;
  save(testDir+L"v2.eqscene",2);ok&=load(testDir+L"v2.eqscene")&&settings.source[0].mic==MicDefaults;save(testDir+L"legacy.eqscene",1);ok&=load(testDir+L"legacy.eqscene")&&channelColors[3]==0&&customPresetNames[3].empty()&&settings.source[3].eq[5]==6;
  busProfile(0,true);connections.output[0]=L"fone-dois";busProfile(0,false);ok&=settings.bus[0].eq[2]==0&&settings.source[3].eq[5]==6;connections.output[0]=L"fone-um";busProfile(0,false);ok&=settings.bus[0].eq[2]==4;
  {std::ofstream bad(testDir+L"invalid.eqscene");bad<<"EQSCENE 1\n3 \"Truncated\"\n";}ok&=!load(testDir+L"invalid.eqscene")&&settings.source[3].eq[5]==6;
  microphones=0;save(testDir+L"hidden-mic.eqscene");microphones=2;ok&=!load(testDir+L"hidden-mic.eqscene")&&microphones==2&&settings.source[3].eq[5]==6;std::ofstream report(testDir+L"scene-selftest.txt");report<<(ok?"PASS":"FAIL")<<" UTF8 scene roundtrip, named presets/colors, legacy scene compatibility, missing identities, independent EQ, headphone profile isolation, truncated/hidden-microphone scene preserves current state\n";CoUninitialize();return ok?0:3;
 }
 if(wcsstr(command,L"--inventory")){std::ofstream f("validation/endpoints.json");f<<"[\n";bool first=true;for(auto& d:devices){if(!first)f<<",\n";first=false;f<<"{\"name\":";jsonString(f,d.name);f<<",\"id\":";jsonString(f,d.id);f<<",\"container_id\":";jsonString(f,d.containerId);f<<",\"instance_id\":";jsonString(f,d.instanceId);f<<",\"transport\":";jsonString(f,d.transport);f<<",\"capture\":"<<(d.capture?"true":"false")<<",\"default\":"<<(d.standard?"true":"false")<<",\"communications\":"<<(d.communications?"true":"false")<<",\"rate\":"<<d.rate<<",\"channels\":"<<d.channels<<",\"eq_line\":"<<d.eqLine<<",\"eq_pair\":"<<d.eqPair<<"}";}f<<"\n]";CoUninitialize();return 0;}
 if(wcsstr(command,L"--telemetry")){auto t=queryTelemetry(true);std::ofstream f("validation/telemetry.txt");f<<utf8(t.status)<<"\nreceiver_present="<<t.receiverPresent<<"\nresponded="<<t.responded<<"\nbattery="<<(t.battery>=0?std::to_string(t.battery):std::string("unavailable"))<<"\ncharging="<<(t.battery>=0?(t.charging?"true":"false"):"unavailable")<<"\nasleep="<<(t.responded?(t.asleep?"true":"false"):"unavailable")<<"\nheadset="<<(t.headsetFirmware.empty()?std::string("unavailable"):utf8(t.headsetFirmware))<<"\ndongle="<<(t.dongleFirmware.empty()?std::string("unavailable"):utf8(t.dongleFirmware))<<"\n"<<utf8(queryWifi());CoUninitialize();return 0;}
#ifdef EQ_EDITOR_SELFTEST
 if(wcsstr(command,L"--selftest-editor")){WNDCLASSW testClass{};testClass.lpfnWndProc=editorProc;testClass.hInstance=inst;testClass.lpszClassName=L"EQEditor";testClass.hCursor=LoadCursor(nullptr,IDC_ARROW);RegisterClassW(&testClass);int result=editorSelfTest();CoUninitialize();return result;}
#endif
 PWSTR appData=nullptr;SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&appData);home=std::wstring(appData?appData:L".")+localFolder;CoTaskMemFree(appData);
 CreateDirectoryW(home.c_str(),nullptr);
 DWORD closePreference=0,size=sizeof(closePreference);
 if(RegGetValueW(HKEY_CURRENT_USER,preferencesKey,L"MinimizeOnClose",RRF_RT_REG_DWORD,nullptr,&closePreference,&size)==ERROR_SUCCESS)
  minimizeOnClose=closePreference!=0;

 const std::wstring versionTitle=std::wstring(windowTitle)+L" v"+executableVersion();
 for(int i=3;i<Sources;i++)settings.source[i].send[0]=true;for(int i=0;i<3;i++)settings.source[i].send[3]=true;prepare(settings);
 const bool restored=load(lastScenePath(),true)||load(lastScenePath()+L".bak",true);
#ifdef EQ_BY_APP
 migrateAppBuses();
 if(names[6]==L"SISTEMA")names[6]=L"APP 4";
 refreshAppBindings();
#endif
 D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,factory.GetAddressOf());DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),reinterpret_cast<IUnknown**>(writeFactory.GetAddressOf()));if(!factory||!writeFactory)return 2;
 writeFactory->CreateTextFormat(L"Segoe UI",nullptr,DWRITE_FONT_WEIGHT_NORMAL,DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,16,L"pt-BR",&normal);writeFactory->CreateTextFormat(L"Segoe UI",nullptr,DWRITE_FONT_WEIGHT_NORMAL,DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,14,L"pt-BR",&fontSmall);writeFactory->CreateTextFormat(L"Segoe UI",nullptr,DWRITE_FONT_WEIGHT_SEMI_BOLD,DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,18,L"pt-BR",&title);
 normal->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);fontSmall->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);title->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
 for(auto fmt:{normal.Get(),fontSmall.Get(),title.Get()}){ComPtr<IDWriteInlineObject> sign;DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};writeFactory->CreateEllipsisTrimmingSign(fmt,&sign);fmt->SetTrimming(&trim,sign.Get());}
 WNDCLASSW wc{};wc.style=CS_DBLCLKS;wc.lpfnWndProc=wndProc;wc.hInstance=inst;wc.lpszClassName=L"EQNative";wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(inst,MAKEINTRESOURCEW(IDI_EQ_APP));if(!wc.hIcon)wc.hIcon=LoadIcon(nullptr,IDI_APPLICATION);RegisterClassW(&wc);wc.style=0;wc.lpfnWndProc=editorProc;wc.lpszClassName=L"EQEditor";wc.hbrBackground=HBRUSH(COLOR_BTNFACE+1);RegisterClassW(&wc);
 SetProcessDPIAware();
#ifdef EQ_BY_APP
 constexpr DWORD windowStyle=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
 POINT cursor{};
 GetCursorPos(&cursor);
 MONITORINFO monitor{sizeof(MONITORINFO)};
 RECT work{};
 if(GetMonitorInfoW(MonitorFromPoint(cursor,MONITOR_DEFAULTTOPRIMARY),&monitor))work=monitor.rcWork;
 else SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
 RECT frame{};
 AdjustWindowRect(&frame,windowStyle,FALSE);
 const LONG frameWidth=frame.right-frame.left,frameHeight=frame.bottom-frame.top;
 const LONG workWidth=work.right-work.left,workHeight=work.bottom-work.top;
 const double scale=std::min({1.0,(workWidth-frameWidth)/1670.0,(workHeight-frameHeight)/double(MixerHeight)});
 const int width=int(1670*scale)+frameWidth,height=int(MixerHeight*scale)+frameHeight;
 window=CreateWindowW(L"EQNative",versionTitle.c_str(),windowStyle,work.left+(workWidth-width)/2,
  work.top+(workHeight-height)/2,width,height,nullptr,nullptr,inst,nullptr);
#else
 window=CreateWindowW(L"EQNative",versionTitle.c_str(),WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1600,910,nullptr,nullptr,inst,nullptr);
#endif
 #ifndef EQ_BY_APP
 if(!RegisterHotKey(window,100,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'M'))notice=L"Atalho global de mute indisponível";for(int i=0;i<5;i++)if(!RegisterHotKey(window,101+i,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'1'+i))notice=L"Um atalho global está em uso por outro programa";
#endif
 ComPtr<IMMDeviceEnumerator> notifications;ComPtr<IMMNotificationClient> listener;listener.Attach(new DeviceEvents(window));if(SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&notifications))))notifications->RegisterEndpointNotificationCallback(listener.Get());
 telemetryStop=CreateEventW(nullptr,TRUE,FALSE,nullptr);telemetryRefresh=CreateEventW(nullptr,FALSE,FALSE,nullptr);telemetryThread=std::thread([]{bool first=true,present=false;HANDLE events[]={telemetryStop,telemetryRefresh};do {auto t=queryTelemetry(first||!present);auto w=queryWifi();SYSTEMTIME st;GetLocalTime(&st);wchar_t time[64];swprintf_s(time,L"%02d:%02d:%02d (hora local)",st.wHour,st.wMinute,st.wSecond);{std::lock_guard<std::mutex> lock(telemetryMutex);if(!first&&present&&t.receiverPresent){t.headsetFirmware=telemetry.headsetFirmware;t.dongleFirmware=telemetry.dongleFirmware;}present=t.receiverPresent;telemetry=t;wifi=w;telemetryTime=time;telemetryTick=GetTickCount64();}first=false;}while(WaitForMultipleObjects(2,events,FALSE,30000)!=WAIT_OBJECT_0);});
#ifdef EQ_BY_APP
 clearSpectrum();audio.setSpectrumBus(spectrumBus);
 pollAppInventory();
 SetTimer(window,3,350,nullptr);
#endif
 SetTimer(window,2,2000,nullptr);
 ShowWindow(window,show);UpdateWindow(window);
 if(restored){startAudio();InvalidateRect(window,nullptr,FALSE);}
 MSG msg;while(GetMessageW(&msg,nullptr,0,0)>0){if(editorHandleMessage(msg))continue;TranslateMessage(&msg);DispatchMessageW(&msg);}if(notifications)notifications->UnregisterEndpointNotificationCallback(listener.Get());listener.Reset();notifications.Reset();if(telemetryThread.joinable())telemetryThread.join();CloseHandle(telemetryStop);CloseHandle(telemetryRefresh);CoUninitialize();return int(msg.wParam);
}

















