#include "audio.h"
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <functiondiscoverykeys_devpkey.h>
#include <avrt.h>
#include <cfgmgr32.h>
#include <devpkey.h>
#include <setupapi.h>
#include <devguid.h>
#include <wrl/client.h>
#include <fstream>
#include <mutex>
#include <set>
#include <cstring>
#ifdef _MSC_VER
#pragma comment(lib,"mmdevapi.lib")
#endif
using Microsoft::WRL::ComPtr;
namespace eq {
static void identifyEqPair(Endpoint& endpoint,IPropertyStore* props){
 static constexpr const wchar_t* names[]={L"EQ Virtual Audio Spotify",L"EQ Virtual Audio Discord",L"EQ Virtual Audio Jogo",L"EQ Virtual Audio Sistema",L"EQ Virtual Audio B1",L"EQ Virtual Audio B2",L"EQ Virtual Audio A1",L"EQ Virtual Audio A2",L"EQ Virtual Audio A3"};
 // Prefer the driver's model-facing interface name. The endpoint friendly name
 // fallback permits Windows to append a localized render/capture suffix.
 std::wstring model;PROPVARIANT value;PropVariantInit(&value);
 if(SUCCEEDED(props->GetValue(PKEY_DeviceInterface_FriendlyName,&value))&&value.vt==VT_LPWSTR&&value.pwszVal)model=value.pwszVal;
 PropVariantClear(&value);
 for(unsigned i=0;i<std::size(names);i++)if(model==names[i]||endpoint.name==names[i]||endpoint.name.find(L" ("+std::wstring(names[i])+L")")!=std::wstring::npos){
  endpoint.eqLine=endpoint.eqPair=i+1;break;
 }
}
static void resolveIdentity(Endpoint& endpoint){
 if(!endpoint.instanceId.empty()||endpoint.containerId.empty()||endpoint.containerId==L"{00000000-0000-0000-FFFF-FFFFFFFFFFFF}"||endpoint.containerId==L"{00000000-0000-0000-0000-000000000000}")return;
 GUID container{};if(FAILED(CLSIDFromString(endpoint.containerId.c_str(),&container)))return;
 HDEVINFO info=SetupDiGetClassDevsW(&GUID_DEVCLASS_MEDIA,nullptr,nullptr,DIGCF_PRESENT);if(info==INVALID_HANDLE_VALUE)return;
 for(DWORD index=0;;index++){
  SP_DEVINFO_DATA device{};device.cbSize=sizeof(device);if(!SetupDiEnumDeviceInfo(info,index,&device))break;
  GUID candidate{};DEVPROPTYPE type=0;DWORD size=0;
  if(SetupDiGetDevicePropertyW(info,&device,&DEVPKEY_Device_ContainerId,&type,reinterpret_cast<BYTE*>(&candidate),sizeof(candidate),&size,0)&&type==DEVPROP_TYPE_GUID&&IsEqualGUID(candidate,container)){
   wchar_t id[MAX_DEVICE_ID_LEN]{};if(CM_Get_Device_IDW(device.DevInst,id,MAX_DEVICE_ID_LEN,0)==CR_SUCCESS){endpoint.instanceId=id;break;}
  }
 }
 SetupDiDestroyDeviceInfoList(info);
}
std::vector<Endpoint> enumerate(){
 std::vector<Endpoint> result;ComPtr<IMMDeviceEnumerator> en;
 if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&en))))return result;
 for(int flow=0;flow<2;flow++){
  std::wstring defaults[2];for(int role=0;role<2;role++){ComPtr<IMMDevice>d;LPWSTR id=nullptr;if(SUCCEEDED(en->GetDefaultAudioEndpoint((EDataFlow)flow,role?eCommunications:eConsole,&d))&&SUCCEEDED(d->GetId(&id))){defaults[role]=id;CoTaskMemFree(id);}}
  ComPtr<IMMDeviceCollection> col;if(FAILED(en->EnumAudioEndpoints((EDataFlow)flow,DEVICE_STATE_ACTIVE,&col)))continue;UINT count=0;col->GetCount(&count);
  for(UINT i=0;i<count;i++){ComPtr<IMMDevice>d;ComPtr<IPropertyStore>props;LPWSTR id=nullptr;Endpoint x;x.capture=flow==1;if(FAILED(col->Item(i,&d))||FAILED(d->GetId(&id)))continue;x.id=id;CoTaskMemFree(id);x.standard=x.id==defaults[0];x.communications=x.id==defaults[1];
   if(SUCCEEDED(d->OpenPropertyStore(STGM_READ,&props))){PROPVARIANT v;PropVariantInit(&v);if(SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName,&v))&&v.vt==VT_LPWSTR)x.name=v.pwszVal;PropVariantClear(&v);
    if(SUCCEEDED(props->GetValue(PKEY_Device_InstanceId,&v))&&v.vt==VT_LPWSTR)x.instanceId=v.pwszVal;PropVariantClear(&v);
    if(SUCCEEDED(props->GetValue(PKEY_Device_ContainerId,&v))&&v.vt==VT_CLSID){wchar_t guid[64];StringFromGUID2(*v.puuid,guid,64);x.containerId=guid;}PropVariantClear(&v);
    if(SUCCEEDED(props->GetValue(PKEY_AudioEndpoint_FormFactor,&v))&&v.vt==VT_UI4)
     x.displayAudio=v.ulVal==DigitalAudioDisplayDevice;
    PropVariantClear(&v);
    if(SUCCEEDED(props->GetValue(PKEY_AudioEngine_DeviceFormat,&v))&&v.vt==VT_BLOB&&
       v.blob.pBlobData&&v.blob.cbSize>=sizeof(WAVEFORMATEX)){
     WAVEFORMATEX format{};
     std::memcpy(&format,v.blob.pBlobData,sizeof(format));
     x.rate=format.nSamplesPerSec;
     x.channels=format.nChannels;
    }
    PropVariantClear(&v);
    identifyEqPair(x,props.Get());
   }
   resolveIdentity(x);DEVINST devinst=0;auto identity=x.instanceId;if(!identity.empty()&&CM_Locate_DevNodeW(&devinst,identity.data(),CM_LOCATE_DEVNODE_NORMAL)==CR_SUCCESS){for(int parent=0;parent<8;parent++){wchar_t raw[MAX_DEVICE_ID_LEN]{};if(CM_Get_Device_IDW(devinst,raw,MAX_DEVICE_ID_LEN,0)==CR_SUCCESS){std::wstring value(raw);if(value.find(L"BTH")!=std::wstring::npos){x.transport=L"Bluetooth (árvore PnP)";break;}if(value.find(L"USB\\VID_")!=std::wstring::npos){x.transport=L"USB • "+value;x.instanceId=value;break;}}DEVINST next=0;if(CM_Get_Parent(&next,devinst,0)!=CR_SUCCESS)break;devinst=next;}}
   result.push_back(x);
  }
 }return result;
}
namespace {
class ProcessActivation final : public IActivateAudioInterfaceCompletionHandler, public IAgileObject {
 std::atomic<ULONG> refs{1};
public:
 AUDIOCLIENT_ACTIVATION_PARAMS params{};
 PROPVARIANT argument{};
 ComPtr<IAudioClient> client;
 std::atomic<HRESULT> result{E_PENDING};
 HRESULT begin(DWORD pid){
  params.ActivationType=AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
  params.ProcessLoopbackParams={pid,PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE};
  argument.vt=VT_BLOB;
  argument.blob={sizeof(params),reinterpret_cast<BYTE*>(&params)};
  ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
  return ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,__uuidof(IAudioClient),&argument,this,&operation);
 }
 HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override {
  if(!out)return E_POINTER;
  *out=nullptr;
  if(id==__uuidof(IUnknown)||id==__uuidof(IActivateAudioInterfaceCompletionHandler))
   *out=static_cast<IActivateAudioInterfaceCompletionHandler*>(this);
  else if(id==__uuidof(IAgileObject))*out=static_cast<IAgileObject*>(this);
  else return E_NOINTERFACE;
  AddRef();return S_OK;
 }
 ULONG STDMETHODCALLTYPE AddRef() override {return ++refs;}
 ULONG STDMETHODCALLTYPE Release() override {auto n=--refs;if(!n)delete this;return n;}
 HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation* operation) override {
  HRESULT activated=E_FAIL;
  ComPtr<IUnknown> object;
  auto hr=operation->GetActivateResult(&activated,&object);
  if(SUCCEEDED(hr))hr=activated;
  if(SUCCEEDED(hr))hr=object.As(&client);
  result.store(hr,std::memory_order_release);
  return S_OK;
 }
};
struct Ring {
 std::array<Stereo,16384> data{};uint64_t w=0,r=0;
 bool push(Stereo s){if(w-r>=data.size())return false;data[w++%data.size()]=s;return true;}
 bool pop(Stereo& s){if(r==w){s={};return false;}s=data[r++%data.size()];return true;}
 size_t size()const{return size_t(w-r);}
 Stereo at(size_t offset)const{return data[(r+offset)%data.size()];}
};
struct Stream {
 ComPtr<IAudioClient> client;ComPtr<IAudioCaptureClient> capture;ComPtr<IAudioRenderClient> render;HANDLE event=nullptr;UINT capacity=0;Ring ring;bool started=false,primed=false;int index=0;double phase=0;
 DWORD processId=0;
 unsigned buses=0;
 StereoPeakLimiter outputLimiter;
 ULONGLONG lastRenderAt=0;
 HANDLE processHandle=nullptr;
 ~Stream(){if(client&&started)client->Stop();if(event)CloseHandle(event);if(processHandle)CloseHandle(processHandle);}
 HRESULT open(IMMDeviceEnumerator* en,const std::wstring& id,bool input,int ix){
  index=ix;ComPtr<IMMDevice> device;HRESULT hr=en->GetDevice(id.c_str(),&device);if(FAILED(hr))return hr;
  ComPtr<IMMEndpoint> endpoint;EDataFlow flow=eAll;
  hr=device.As(&endpoint);if(FAILED(hr))return hr;
  hr=endpoint->GetDataFlow(&flow);if(FAILED(hr))return hr;
  if(!input&&flow!=eRender)return E_INVALIDARG;
  hr=device->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,&client);if(FAILED(hr))return hr;
  return initialize(input,input&&flow==eRender);
 }
 HRESULT initialize(bool input,bool loopback){
  WAVEFORMATEX fmt{WAVE_FORMAT_IEEE_FLOAT,2,48000,48000*8,8,32,0};
  DWORD flags=AUDCLNT_STREAMFLAGS_EVENTCALLBACK|AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
  if(loopback)flags|=AUDCLNT_STREAMFLAGS_LOOPBACK;
  auto hr=client->Initialize(AUDCLNT_SHAREMODE_SHARED,flags,processId?0:200000,0,&fmt,nullptr);if(FAILED(hr))return hr;
  if(processId)capacity=Block*4;
  else {
   hr=client->GetBufferSize(&capacity);
   if(FAILED(hr))return hr;
   if(!capacity)return E_UNEXPECTED;
  }
  event=CreateEventW(nullptr,FALSE,FALSE,nullptr);if(!event)return HRESULT_FROM_WIN32(GetLastError());
  hr=client->SetEventHandle(event);if(FAILED(hr))return hr;
  if(input)hr=client->GetService(IID_PPV_ARGS(&capture));else hr=client->GetService(IID_PPV_ARGS(&render));return hr;
 }
 HRESULT start(){
  if(render){
   BYTE* buffer=nullptr;
   auto hr=render->GetBuffer(capacity,&buffer);
   if(FAILED(hr))return hr;
   hr=render->ReleaseBuffer(capacity,AUDCLNT_BUFFERFLAGS_SILENT);
   if(FAILED(hr))return hr;
  }
  const auto hr=client->Start();
  started=SUCCEEDED(hr);
  if(started&&render)lastRenderAt=GetTickCount64();
  return hr;
 }
};
// Driver calls may stall during endpoint startup. Keep at most one startup
// per slot and let the DSP and window stop without waiting for a stuck driver.
struct StreamStartup {
 std::atomic<HRESULT> result{E_PENDING};
 std::atomic<bool> canceled{false};
 std::unique_ptr<Stream> stream;
 ULONGLONG deadline=GetTickCount64()+4000;

 template<class Open> static std::shared_ptr<StreamStartup> launch(Open open){
  auto startup=std::make_shared<StreamStartup>();
  std::thread([startup,open=std::move(open)]{
   auto hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
   if(SUCCEEDED(hr)){
    auto stream=std::make_unique<Stream>();
    hr=open(*stream,startup->canceled);
    if(SUCCEEDED(hr)&&!startup->canceled)startup->stream=std::move(stream);
    stream.reset();
    CoUninitialize();
   }
   startup->result.store(hr,std::memory_order_release);
  }).detach();
  return startup;
 }
};

HRESULT openProcessStream(Stream& s,int index,DWORD pid,const std::atomic<bool>& canceled){
 s.index=index;
 s.processId=pid;
 s.processHandle=OpenProcess(SYNCHRONIZE,FALSE,pid);
 if(!s.processHandle)return HRESULT_FROM_WIN32(GetLastError());
 ComPtr<ProcessActivation> activation;
 activation.Attach(new ProcessActivation);
 auto hr=activation->begin(pid);
 if(FAILED(hr))return hr;
 while((hr=activation->result.load(std::memory_order_acquire))==E_PENDING&&!canceled)
  Sleep(5);
 if(canceled)return HRESULT_FROM_WIN32(ERROR_CANCELLED);
 if(FAILED(hr))return hr;
 s.client=activation->client;
 hr=s.initialize(true,true);
 if(SUCCEEDED(hr)&&!canceled){
  hr=s.client->Start();
  s.started=SUCCEEDED(hr);
 }
 return hr;
}
#pragma pack(push,1)
struct WavHeader {char riff[4]={'R','I','F','F'};uint32_t size=36;char wave[4]={'W','A','V','E'},fmt[4]={'f','m','t',' '};uint32_t fmtSize=16;uint16_t format=3,channels=2;uint32_t rate=48000,byteRate=384000;uint16_t align=8,bits=32;char data[4]={'d','a','t','a'};uint32_t bytes=0;};
#pragma pack(pop)
struct Recorded {std::array<Stereo,Block> samples{};unsigned n=0;};
struct Published {
 std::array<std::atomic<float>,3> compressorLevel{},compressorReduction{};
 std::array<std::atomic<float>,Sources+Buses> peak{},reduction{};std::array<std::atomic<uint64_t>,Sources> captured{};std::array<std::atomic<uint64_t>,Buses> rendered{};
 std::atomic<uint64_t> blocks{0},under{0},over{0},discontinuous{0},runtimeDiscontinuous{0};std::atomic<double> us{0},p999{0},maxRatio{0};std::atomic<unsigned> buffer{0},inputs{0},outputs{0},startupDiscontinuous{0},endpointRetries{0},recoveryFaults{0};
 void store(const Metrics& m){for(int mic=0;mic<3;mic++){compressorLevel[mic]=m.compressorLevel[mic];compressorReduction[mic]=m.compressorReduction[mic];}for(int i=0;i<Sources+Buses;i++){peak[i].store(m.peak[i],std::memory_order_relaxed);reduction[i].store(m.reduction[i],std::memory_order_relaxed);}for(int i=0;i<Sources;i++)captured[i].store(m.capturedFrames[i],std::memory_order_relaxed);for(int b=0;b<Buses;b++)rendered[b].store(m.renderedFrames[b],std::memory_order_relaxed);blocks=m.blocks;under=m.underruns;over=m.overruns;discontinuous=m.discontinuities;runtimeDiscontinuous=m.runtimeDiscontinuities;startupDiscontinuous=m.startupDiscontinuityMask;endpointRetries=m.endpointRetries;recoveryFaults.store(m.recoveryFaults,std::memory_order_relaxed);us=m.dspUs;p999=m.dspP999BudgetPercent;maxRatio=m.dspMaxBudgetPercent;buffer=m.buffer;inputs=m.inputsMask;outputs=m.outputsMask;}
 Metrics load(){Metrics m;for(int mic=0;mic<3;mic++){m.compressorLevel[mic]=compressorLevel[mic];m.compressorReduction[mic]=compressorReduction[mic];}for(int i=0;i<Sources+Buses;i++){m.peak[i]=peak[i].load(std::memory_order_relaxed);m.reduction[i]=reduction[i].load(std::memory_order_relaxed);}for(int i=0;i<Sources;i++)m.capturedFrames[i]=captured[i].load(std::memory_order_relaxed);for(int b=0;b<Buses;b++)m.renderedFrames[b]=rendered[b].load(std::memory_order_relaxed);m.blocks=blocks;m.underruns=under;m.overruns=over;m.discontinuities=discontinuous;m.runtimeDiscontinuities=runtimeDiscontinuous;m.startupDiscontinuityMask=startupDiscontinuous;m.endpointRetries=endpointRetries;m.recoveryFaults=recoveryFaults.load(std::memory_order_relaxed);m.dspUs=us;m.dspP999BudgetPercent=p999;m.dspMaxBudgetPercent=maxRatio;m.buffer=buffer;m.inputsMask=inputs;m.outputsMask=outputs;return m;}
};
static_assert(std::atomic<unsigned>::is_always_lock_free&&std::atomic<double>::is_always_lock_free&&std::atomic<uint64_t>::is_always_lock_free,"x64 lock-free metrics required");
}
struct Audio::Impl {
 static constexpr int CaptureSlots=PlayerSource+int(MaxSystemCaptures);
 std::atomic<int> spectrumBus{-1};
 Mailbox<SpectrumFrame> spectrum;
 HANDLE halt=CreateEventW(nullptr,TRUE,FALSE,nullptr),recordEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr);
 std::thread thread,writer;std::atomic<bool> active{false},opening{false},recording{false},recordInFlight{false},writerStop{false};std::atomic<int> recordBus{3};
 Mailbox<Settings> changes;Published published;Queue<Recorded,256> disk;
 std::mutex textMutex;std::wstring message=L"Motor parado — selecione entradas e saídas";
 Connections connections;Settings initial;Metrics last;std::vector<Stereo> song;size_t songPosition=0;bool songEnabled=false;
 std::array<std::atomic<DWORD>,PlayerSource> processIds{};
 std::array<std::atomic<HRESULT>,CaptureSlots> processResults{};
 std::array<std::shared_ptr<StreamStartup>,CaptureSlots> processStartups;
 SystemProcesses systemProcesses{};
 Mailbox<SystemProcesses> systemChanges;
 std::array<std::shared_ptr<StreamStartup>,Sources+Buses> physicalStartups;
 void status(const std::wstring& v){std::lock_guard<std::mutex> lock(textMutex);message=v;}
 void run(Settings settings){
  CoInitializeEx(nullptr,COINIT_MULTITHREADED);DWORD task=0;HANDLE mm=AvSetMmThreadCharacteristicsW(L"Pro Audio",&task);
  {
   ComPtr<IMMDeviceEnumerator> en;HRESULT hr=CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&en));
   std::array<std::unique_ptr<Stream>,CaptureSlots> ins;
   std::vector<std::unique_ptr<Stream>> outs;std::vector<HANDLE> events{halt};std::wstring failures;
   auto appendFailure=[&](bool input,int index,HRESULT result){
    wchar_t b[96];swprintf_s(b,L" %s%d: HRESULT 0x%08X",input?L"Fonte ":L"Bus ",index+1,unsigned(result));failures+=b;
   };
   auto add=[&](std::unique_ptr<Stream> stream,bool input,int index){
    if(input){ins[index]=std::move(stream);return;}
    const auto& endpoint=connections.output[index];
    for(int bus=index;bus<Buses;bus++)if(connections.output[bus]==endpoint)stream->buses|=1u<<bus;
    outs.push_back(std::move(stream));
   };
   Metrics m;
   std::array<bool,Sources+Buses> duplicateFault{};
   auto recordPhysicalResult=[&](int slot,HRESULT result){
    // Output aliases share the first matching physical endpoint slot.
    if(slot>=Sources){
     int bus=slot-Sources;
     const auto& id=connections.output[bus];
     slot=Sources+int(std::find(connections.output.begin(),connections.output.begin()+bus,id)-connections.output.begin());
    }
    duplicateFault[slot]=(result==HRESULT_FROM_WIN32(RPC_S_DUPLICATE_ENDPOINT));
    m.recoveryFaults=unsigned(std::count(duplicateFault.begin(),duplicateFault.end(),true));
   };
   std::array<bool,Sources+Buses> physicalSlots{};
   std::array<ULONGLONG,Sources+Buses> retryPhysicalAt{};
   auto launchPhysical=[&](int slot){
    const bool input=slot<Sources;const int index=input?slot:slot-Sources;
    const auto& id=input?connections.input[index]:connections.output[index];
    physicalStartups[slot]=StreamStartup::launch([id,input,index](Stream& s,const std::atomic<bool>& canceled){
     ComPtr<IMMDeviceEnumerator> enumerator;
     auto result=CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&enumerator));
     if(SUCCEEDED(result)&&!canceled)result=s.open(enumerator.Get(),id,input,index);
     if(SUCCEEDED(result)&&!canceled)result=s.start();
     return result;
    });
   };
   if(connections.allowInternalOnly){
    // Start the independent devices in parallel. A failed output leaves the
    // remaining physical buses and the internal recorder available.
    std::array<bool,Sources+Buses> queued{};
    for(int slot=0;slot<int(queued.size());slot++){
     const bool input=slot<Sources;const int index=input?slot:slot-Sources;
     if(input&&index>=PlayerSource)continue;
     const auto& id=input?connections.input[index]:connections.output[index];
     if(id.empty())continue;
     // The DSP mixes buses sharing a device before writing a single stream.
     if(!input&&std::find(connections.output.begin(),connections.output.begin()+index,id)!=connections.output.begin()+index)continue;
     physicalSlots[slot]=true;
     auto& job=physicalStartups[slot];
     if(job&&job->result.load(std::memory_order_acquire)==E_PENDING){
      appendFailure(input,index,HRESULT_FROM_WIN32(ERROR_TIMEOUT));continue;
     }
     launchPhysical(slot);
     queued[slot]=true;
    }
    auto deadline=GetTickCount64()+4000;
    while(WaitForSingleObject(halt,5)==WAIT_TIMEOUT&&GetTickCount64()<deadline){
     bool waiting=false;
     for(int slot=0;slot<int(queued.size());slot++)
      if(queued[slot]&&physicalStartups[slot]->result.load(std::memory_order_acquire)==E_PENDING)waiting=true;
     if(!waiting)break;
    }
    for(int slot=0;slot<int(queued.size());slot++)if(queued[slot]){
     const bool input=slot<Sources;const int index=input?slot:slot-Sources;
     auto& job=physicalStartups[slot];
     auto result=job->result.load(std::memory_order_acquire);
     if(result==E_PENDING){job->canceled=true;result=HRESULT_FROM_WIN32(ERROR_TIMEOUT);}
     else {
      recordPhysicalResult(slot,result);
      if(SUCCEEDED(result)&&job->stream)add(std::move(job->stream),input,index);
      job.reset();
     }
     retryPhysicalAt[slot]=GetTickCount64()+5000;
     if(FAILED(result))appendFailure(input,index,result);
    }
   }else if(SUCCEEDED(hr)){
    auto open=[&](const std::wstring& id,bool input,int index){
     if(id.empty())return;
     auto s=std::make_unique<Stream>();
     auto result=s->open(en.Get(),id,input,index);
     recordPhysicalResult(input?index:Sources+index,result);
     if(FAILED(result)){appendFailure(input,index,result);return;}
     add(std::move(s),input,index);
    };
    for(int i=0;i<PlayerSource;i++)open(connections.input[i],true,i);
    for(int b=0;b<Buses;b++)open(connections.output[b],false,b);
   }
   published.store(m);
   if(outs.empty()&&!connections.allowInternalOnly){status(L"Sem saída ativa. Selecione A1–A3 ou endpoint EQ Virtual Audio B1/B2."+failures);SetEvent(halt);}
   else {
    Settings previousSettings=settings;Dsp dsp,previous;int transition=0;m.buffer=outs.empty()?0:outs.front()->capacity;
    std::array<std::array<Stereo,Block>,Sources> input{};
    BusAudio output{},previousOutput{};
    std::array<AppMonitorMix,FirstAppBus> appMonitor;
    SpectrumFrame spectrumFrame;
    size_t spectrumFill=0;
    if(!connections.allowInternalOnly){
     for(auto& s:ins)if(s){const auto result=s->start();recordPhysicalResult(s->index,result);if(FAILED(result))appendFailure(true,s->index,result);}
     for(auto& s:outs){const auto result=s->start();recordPhysicalResult(Sources+s->index,result);if(FAILED(result))appendFailure(false,s->index,result);}
    }
    for(auto& s:ins)if(s&&s->started)m.inputsMask|=1u<<s->index;for(auto& s:outs)if(s->started)m.outputsMask|=s->buses;
    bool started=true;for(auto& s:outs)started&=s->started;
    published.store(m);
    if(!started){status(L"Falha ao iniciar um destino"+failures);SetEvent(halt);}
    else {active=true;status((outs.empty()?std::wstring(L"DSP e gravação interna • sem saída física"):L"WASAPI real • 48 kHz / float estéreo • "+std::to_wstring(m.buffer)+L" frames")+(failures.empty()?L"":L" • falhas:"+failures));}
    opening=false;
    LARGE_INTEGER freq;QueryPerformanceFrequency(&freq);int publish=0;std::array<uint64_t,1024> histogram{};
    LARGE_INTEGER clock;QueryPerformanceCounter(&clock);double remainingFrames=0;
    std::array<DWORD,CaptureSlots> assigned{},pendingPid{};
    std::array<ULONGLONG,CaptureSlots> retryProcessAt{};
    SystemProcesses targets{};
    for(auto& result:processResults)result=S_OK;
    for(;;){
     events.resize(1);
     for(auto& s:outs)events.push_back(s->event);
     for(auto& s:ins)if(s&&s->started)events.push_back(s->event);
     auto wait=WaitForMultipleObjects(DWORD(events.size()),events.data(),FALSE,
       connections.allowInternalOnly?(outs.empty()?10:20):1000);
     if(wait==WAIT_OBJECT_0)break;
     if(wait==WAIT_FAILED){status(L"Falha ao aguardar os dispositivos WASAPI: "+std::to_wstring(GetLastError()));break;}
     if(WaitForSingleObject(halt,0)==WAIT_OBJECT_0)break;
     const auto now=GetTickCount64();
     for(int slot=0;slot<int(physicalSlots.size());slot++)if(physicalSlots[slot]){
      const bool isInput=slot<Sources;const int index=isInput?slot:slot-Sources;
      const auto mask=1u<<index;
      if((isInput?m.inputsMask:m.outputsMask)&mask)continue;
      auto& job=physicalStartups[slot];
      if(job){
       const auto result=job->result.load(std::memory_order_acquire);
       if(result==E_PENDING){if(now>=job->deadline)job->canceled=true;continue;}
       recordPhysicalResult(slot,result);
       if(SUCCEEDED(result)&&!job->canceled&&job->stream){
        add(std::move(job->stream),isInput,index);
        if(isInput)m.inputsMask|=mask;
        else {m.outputsMask|=outs.back()->buses;m.buffer=outs.front()->capacity;}
        status(std::wstring(isInput?L"Entrada reconectada • Fonte ":L"Saída reconectada • Bus ")+std::to_wstring(index+1));
        published.store(m);
       }
       job.reset();
       retryPhysicalAt[slot]=now+5000;
      }
      if(now>=retryPhysicalAt[slot]&&!((isInput?m.inputsMask:m.outputsMask)&mask)){
       launchPhysical(slot);
       ++m.endpointRetries;
      }
     }
     systemChanges.consume(targets);
     for(int i=0;i<int(ins.size());i++){
      auto& s=ins[i];
      const bool system=i>=PlayerSource;
      if(!system&&!connections.input[i].empty())continue;
      auto& startup=processStartups[i];
      DWORD pid=system?targets[i-PlayerSource]:processIds[i].load();
      if(system&&pid&&std::find(assigned.begin(),assigned.begin()+PlayerSource,pid)!=assigned.begin()+PlayerSource)pid=0;
      const unsigned mask=system?0u:1u<<i;
      if(assigned[i]!=pid){
       assigned[i]=pid;
       s.reset();m.inputsMask&=~mask;
       if(!system)m.capturedFrames[i]=0;
       m.startupDiscontinuityMask&=~mask;
       processResults[i]=pid?E_PENDING:S_OK;
       retryProcessAt[i]=0;
       if(startup)startup->canceled=true;
      }
      if(s&&s->processHandle&&WaitForSingleObject(s->processHandle,0)==WAIT_OBJECT_0){
       m.inputsMask&=~mask;s.reset();processResults[i]=HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
      }
      if(startup){
       auto result=startup->result.load(std::memory_order_acquire);
       if(result==E_PENDING){
        if(pid&&GetTickCount64()>=startup->deadline){
         startup->canceled=true;processResults[i]=HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        }
        continue;
       }
       if(pid&&pid==pendingPid[i]&&!startup->canceled){
        processResults[i]=result;
        s=std::move(startup->stream);
        if(s)m.inputsMask|=mask;
       }else if(pid&&pid!=pendingPid[i])processResults[i]=E_PENDING;
       retryProcessAt[i]=now+10000;
       startup.reset();
      }
      if(pid&&!s&&(processResults[i].load()==E_PENDING||now>=retryProcessAt[i])){
       pendingPid[i]=pid;
       processResults[i]=E_PENDING;
       startup=StreamStartup::launch([source=system?SystemSource:i,pid](Stream& stream,const std::atomic<bool>& canceled){
        return openProcessStream(stream,source,pid,canceled);
       });
      }
     }
     Settings next;if(changes.consume(next)){
      previousSettings=settings;previous=dsp;settings=next;transition=960;
      // A fade between effect settings must never reintroduce a route that
      // has just been cut. Keep using the old DSP only for still-open routes.
      restrictPreviousRoutes(previousSettings,settings);
     }
     bool lost=false;
     m.inputsMask&=~(1u<<SystemSource);
     for(int slot=0;slot<int(ins.size());slot++){
      auto& s=ins[slot];if(!s||!s->started)continue;UINT n=0;hr=s->capture->GetNextPacketSize(&n);
      while(SUCCEEDED(hr)&&n){BYTE* raw=nullptr;DWORD flags=0;UINT count=0;hr=s->capture->GetBuffer(&raw,&count,&flags,nullptr,nullptr);if(FAILED(hr))break;
       if(flags&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY){m.discontinuities++;if(m.capturedFrames[s->index]==0)m.startupDiscontinuityMask|=1u<<s->index;else m.runtimeDiscontinuities++;}
       m.capturedFrames[s->index]+=count;
       auto samples=reinterpret_cast<Stereo*>(raw);for(UINT i=0;i<count;i++)if(!s->ring.push((flags&AUDCLNT_BUFFERFLAGS_SILENT)?Stereo{}:samples[i]))m.overruns++;
       hr=s->capture->ReleaseBuffer(count);
       if(SUCCEEDED(hr))hr=s->capture->GetNextPacketSize(&n);
      }
      if(FAILED(hr)){
       if(!s->processId){
        recordPhysicalResult(s->index,hr);published.store(m);
        if(!connections.allowInternalOnly){lost=true;continue;}
        appendFailure(true,s->index,hr);
       retryPhysicalAt[s->index]=now+5000;
        m.inputsMask&=~(1u<<s->index);s.reset();
        status(L"Falha de entrada WASAPI •"+failures);
        continue;
       }
       processResults[slot]=hr;
       retryProcessAt[slot]=now+10000;
       if(slot<PlayerSource)m.inputsMask&=~(1u<<s->index);
       s.reset();
      }
      if(s&&slot>=PlayerSource)m.inputsMask|=1u<<SystemSource;
     }
     UINT masterFrames=0;
     auto renderFailure=[&](Stream& s,HRESULT result){
      recordPhysicalResult(Sources+s.index,result);published.store(m);
      appendFailure(false,s.index,result);
      if(!connections.allowInternalOnly){lost=true;return;}
      m.outputsMask&=~s.buses;
      retryPhysicalAt[Sources+s.index]=now+5000;
      if(s.started)s.client->Stop();
      s.started=false;
     };
     if(outs.empty()){
      LARGE_INTEGER counter;QueryPerformanceCounter(&counter);
      remainingFrames=std::min(double(Rate)/10,remainingFrames+double(counter.QuadPart-clock.QuadPart)*Rate/freq.QuadPart);
      clock=counter;masterFrames=UINT(remainingFrames);remainingFrames-=masterFrames;
     }else{
      UINT padding=0;hr=outs.front()->client->GetCurrentPadding(&padding);
      if(FAILED(hr))renderFailure(*outs.front(),hr);
      else masterFrames=outs.front()->capacity-padding;
     }
     UINT needed=masterFrames;
     while(needed){int n=int(std::min<UINT>(Block,needed));
      for(auto& c:input)std::fill_n(c.begin(),n,Stereo{});
      for(auto& s:ins){if(!s||!s->started)continue;
       size_t targetFill=std::min<size_t>(s->capacity,2048);if(!s->primed&&s->ring.size()>=targetFill)s->primed=true;
       double step=1+std::clamp((double(s->ring.size())-double(targetFill))/std::max(double(targetFill),1.)*.001,-.002,.002);
       for(int i=0;i<n;i++){
        if(!s->primed||s->ring.size()<2){if(s->ring.size()<2){s->primed=false;s->phase=0;}continue;}
        auto a=s->ring.at(0),b=s->ring.at(1);auto& sample=input[s->index][i];
        sample.l+=float(a.l+(b.l-a.l)*s->phase);sample.r+=float(a.r+(b.r-a.r)*s->phase);s->phase+=step;
        while(s->phase>=1&&s->ring.size()>1){Stereo discard;s->ring.pop(discard);s->phase-=1;}
       }
      }
      if(songEnabled)for(int i=0;i<n&&songPosition<song.size();i++)input[PlayerSource][i]=song[songPosition++];
      LARGE_INTEGER begin,end;QueryPerformanceCounter(&begin);dsp.process(input,output,n,settings);
      if(transition>0){previous.process(input,previousOutput,n,previousSettings);for(int f=0;f<n;f++){float mix=1-std::max(0,transition-f)/960.f;for(int b=0;b<Buses;b++){output[b][f].l=previousOutput[b][f].l*(1-mix)+output[b][f].l*mix;output[b][f].r=previousOutput[b][f].r*(1-mix)+output[b][f].r*mix;}}transition=std::max(0,transition-n);}QueryPerformanceCounter(&end);
      double us=double(end.QuadPart-begin.QuadPart)*1e6/freq.QuadPart;double ratio=us/(n*1e6/Rate)*100;m.dspUs=std::max(m.dspUs,us);m.dspMaxBudgetPercent=std::max(m.dspMaxBudgetPercent,ratio);histogram[std::min(1023,int(ratio*10))]++;m.blocks++;
      for(auto& s:outs){
       if(!s->started)continue;
       const auto primary=1u<<s->index;
       AppMonitorMix* monitor=nullptr;
       if(s->index<FirstAppBus&&s->buses==primary){
        auto& mix=appMonitor[s->index];
        mix.select(settings.appMonitor,s->index);
        if(mix.active())monitor=&mix;
       }
       const auto& local=settings.bus[s->index];
       for(int f=0;f<n;f++){
        auto sample=output[s->index][f];
        if(monitor){
         const auto preview=monitor->mix(output,s->index,f);
         sample=local.enabled&&!local.mute?preview:Stereo{};
        }else if(s->buses!=primary){
         for(int bus=s->index+1;bus<Buses;bus++)if(s->buses&(1u<<bus)){
          sample.l+=output[bus][f].l;
          sample.r+=output[bus][f].r;
         }
          sample=s->outputLimiter.process(sample);
        }
        if(!s->ring.push(sample))m.overruns++;
       }
      }
      const int analysisBus=spectrumBus.load(std::memory_order_relaxed);
      if(analysisBus!=spectrumFrame.bus){spectrumFrame.bus=analysisBus;spectrumFill=0;}
      if(analysisBus>=0){
       for(int f=0;f<n;f++){
        spectrumFrame.samples[spectrumFill++]=output[analysisBus][f];
        if(spectrumFill==SpectrumSamples){spectrum.publish(spectrumFrame);spectrumFill=0;}
       }
      }
      if(recording.load(std::memory_order_acquire)){recordInFlight.store(true,std::memory_order_release);if(recording.load(std::memory_order_acquire)){Recorded block;block.n=n;std::copy_n(output[recordBus.load()].begin(),n,block.samples.begin());if(!disk.push(block)){m.overruns++;recording=false;}SetEvent(recordEvent);}recordInFlight.store(false,std::memory_order_release);}
      needed-=n;
     }
     // The master must submit exactly the frames produced from its padding snapshot.
     // Re-querying padding here can request another device period that was not mixed yet.
     for(size_t destination=0;destination<outs.size();destination++){auto& s=outs[destination];if(!s->started)continue;UINT n=masterFrames;if(destination!=0){UINT pad=0;hr=s->client->GetCurrentPadding(&pad);if(FAILED(hr)){renderFailure(*s,hr);continue;}n=s->capacity-pad;}
      if(!n){
       if(connections.allowInternalOnly&&now>=s->lastRenderAt+3000)
        renderFailure(*s,HRESULT_FROM_WIN32(ERROR_TIMEOUT));
       continue;
      }
      BYTE* raw=nullptr;hr=s->render->GetBuffer(n,&raw);if(FAILED(hr)){renderFailure(*s,hr);continue;}
      auto samples=reinterpret_cast<Stereo*>(raw);
      if(destination==0){for(UINT i=0;i<n;i++)if(!s->ring.pop(samples[i]))m.underruns++;}
      else {
       size_t targetFill=std::min<size_t>(s->capacity*2,4096);
       if(!s->primed&&s->ring.size()>=targetFill)s->primed=true;
       double step=1+std::clamp((double(s->ring.size())-double(targetFill))/std::max(double(targetFill),1.)*.002,-.003,.003);
       for(UINT i=0;i<n;i++){
        if(!s->primed){samples[i]={};continue;}
        if(s->ring.size()<2){samples[i]={};m.underruns++;s->primed=false;s->phase=0;continue;}
        auto a=s->ring.at(0),b=s->ring.at(1);samples[i]={float(a.l+(b.l-a.l)*s->phase),float(a.r+(b.r-a.r)*s->phase)};s->phase+=step;
        while(s->phase>=1&&s->ring.size()>1){Stereo discard;s->ring.pop(discard);s->phase-=1;}
       }
      }
      hr=s->render->ReleaseBuffer(n,0);
      if(SUCCEEDED(hr)){
       s->lastRenderAt=now;
       for(int bus=s->index;bus<Buses;bus++)if(s->buses&(1u<<bus))m.renderedFrames[bus]+=n;
      }else renderFailure(*s,hr);
     }
     if(std::any_of(outs.begin(),outs.end(),[](const auto& s){return !s->started;})){
      const bool masterLost=!outs.front()->started;
      outs.erase(std::remove_if(outs.begin(),outs.end(),[](const auto& s){return !s->started;}),outs.end());
      if(masterLost){
       if(outs.empty()){QueryPerformanceCounter(&clock);remainingFrames=0;}
       else {outs.front()->ring.r=outs.front()->ring.w;outs.front()->phase=0;}
       m.buffer=outs.empty()?0:outs.front()->capacity;
      }
      published.store(m);
      status((outs.empty()?L"Sem saída ativa":L"Demais saídas continuam ativas")+std::wstring(L" • falhas:")+failures);
     }
     if(++publish>=4){uint64_t count=0,rank=uint64_t(ceil(m.blocks*.999));for(int bucket=0;bucket<1024;bucket++){count+=histogram[bucket];if(count>=rank){m.dspP999BudgetPercent=bucket==1023?m.dspMaxBudgetPercent:(bucket+1)/10.;break;}}m.peak=dsp.peak;m.reduction=dsp.reduction;m.compressorLevel=dsp.compressorLevel;m.compressorReduction=dsp.compressorReduction;published.store(m);dsp.peak.fill(0);dsp.reduction.fill(0);dsp.compressorLevel.fill(-180);dsp.compressorReduction.fill(0);publish=0;}
     if(lost){status(L"Dispositivo desconectado/erro WASAPI — motor parado."+failures);break;}
    }
    for(auto& job:processStartups)if(job)job->canceled=true;
    for(auto& job:physicalStartups)if(job)job->canceled=true;
    m.peak.fill(0);m.reduction.fill(0);m.compressorLevel.fill(-180);m.compressorReduction.fill(0);m.inputsMask=0;m.outputsMask=0;published.store(m);
   }
  }
  active=false;opening=false;if(mm)AvRevertMmThreadCharacteristics(mm);CoUninitialize();
 }
 ~Impl(){CloseHandle(halt);CloseHandle(recordEvent);}
};
Audio::Audio():p(new Impl){}Audio::~Audio(){stop();}
bool Audio::start(const Connections& c,const Settings& s){stop();
 std::set<std::wstring> used;for(int i=0;i<PlayerSource;i++)if(!c.input[i].empty()&&!used.insert(c.input[i]).second){p->status(L"Uma entrada não pode representar duas fontes independentes");return false;}
 for(auto& id:c.output)if(!id.empty()&&used.count(id)){p->status(L"Realimentação bloqueada: endpoint usado como entrada e saída");return false;}
 if(!c.allowInternalOnly){
  used.clear();for(auto& id:c.output)if(!id.empty()&&!used.insert(id).second){p->status(L"Destinos duplicados: escolha endpoints diferentes");return false;}
 }
 p->connections=c;p->initial=s;p->published.store(Metrics{});p->changes.reset(s);ResetEvent(p->halt);
 p->systemChanges.reset({});
 p->systemChanges.publish(p->systemProcesses);
 p->status(L"Abrindo dispositivos de áudio…");
 p->opening=true;
 p->thread=std::thread([this,s]{p->run(s);});return true;
}
void Audio::stop(){bool was=p->active;SetEvent(p->halt);if(p->thread.joinable())p->thread.join();p->active=false;stopRecord();if(was)p->status(L"Motor parado • identidades e parâmetros preservados");}
bool Audio::update(const Settings& s){p->initial=s;p->changes.publish(s);return true;}bool Audio::running()const{return p->active;}
bool Audio::starting()const{return p->opening;}
bool Audio::setProcessCapture(int strip,DWORD pid){
 if(strip<0||strip>=int(p->processIds.size())||pid==GetCurrentProcessId())return false;
 p->processIds[strip]=pid;return true;
}
void Audio::setSystemProcesses(const SystemProcesses& processes){
 p->systemProcesses=processes;
 for(auto& pid:p->systemProcesses)if(pid==GetCurrentProcessId())pid=0;
 p->systemChanges.publish(p->systemProcesses);
}
HRESULT Audio::processCaptureResult(int strip)const{
 return strip>=0&&strip<PlayerSource?p->processResults[strip].load():E_INVALIDARG;
}
Metrics Audio::metrics(){return p->published.load();}
void Audio::setSpectrumBus(int bus){p->spectrumBus=bus>=0&&bus<Buses?bus:-1;}
bool Audio::readSpectrum(SpectrumFrame& frame){return p->spectrum.consume(frame);}
std::wstring Audio::status(){std::lock_guard<std::mutex> lock(p->textMutex);return p->message;}
bool Audio::record(const std::wstring& path,int bus){stopRecord();if(!running()||bus<0||bus>=Buses)return false;
 auto file=std::make_shared<std::ofstream>(path,std::ios::binary|std::ios::trunc);if(!*file)return false;WavHeader h;file->write(reinterpret_cast<char*>(&h),sizeof(h));Recorded old;while(p->disk.pop(old)){}p->recordBus=bus;p->writerStop=false;
 p->writer=std::thread([this,file]{WavHeader h;Recorded b;while(!p->writerStop||p->recording){WaitForSingleObject(p->recordEvent,100);while(p->disk.pop(b)){auto bytes=b.n*sizeof(Stereo);file->write(reinterpret_cast<char*>(b.samples.data()),bytes);h.bytes+=uint32_t(bytes);if(!*file||h.bytes>0xF0000000){p->recording=false;p->status(L"Gravação interrompida: disco/limite WAV");break;}}if(p->writerStop)break;}while(p->disk.pop(b)){file->write(reinterpret_cast<char*>(b.samples.data()),b.n*sizeof(Stereo));h.bytes+=b.n*sizeof(Stereo);}h.size=36+h.bytes;file->seekp(0);file->write(reinterpret_cast<char*>(&h),sizeof(h));file->close();});
 p->recording=true;return true;
}
void Audio::stopRecord(){p->recording=false;while(p->recordInFlight.load(std::memory_order_acquire))Sleep(1);p->writerStop=true;SetEvent(p->recordEvent);if(p->writer.joinable())p->writer.join();}
bool Audio::isRecording()const{return p->recording;}
bool Audio::play(const std::wstring& path){bool was=running()||starting();auto c=p->connections;auto settings=p->initial;stop();std::ifstream f(path,std::ios::binary);WavHeader h;f.read(reinterpret_cast<char*>(&h),sizeof(h));
 bool valid=f&&memcmp(h.riff,"RIFF",4)==0&&memcmp(h.wave,"WAVE",4)==0&&memcmp(h.fmt,"fmt ",4)==0&&h.fmtSize==16&&memcmp(h.data,"data",4)==0&&h.channels==2&&h.rate==48000&&(h.format==3||h.format==1)&&(h.bits==32||h.bits==16)&&h.bytes<=384000*120&&h.align==h.channels*h.bits/8&&h.bytes%h.align==0;
 if(valid){p->song.resize(h.bytes/h.align);if(h.format==3&&h.bits==32)f.read(reinterpret_cast<char*>(p->song.data()),h.bytes);else if(h.format==1&&h.bits==16){for(auto& s:p->song){int16_t v[2];f.read(reinterpret_cast<char*>(v),4);s={v[0]/32768.f,v[1]/32768.f};}}else valid=false;valid=valid&&bool(f);}
 p->songEnabled=valid;p->songPosition=0;if(!valid)std::vector<Stereo>{}.swap(p->song);if(was)start(c,settings);if(!valid)p->status(L"WAV incompatível: PCM16/float32 estéreo 48 kHz, cabeçalho canônico, até 120 s");return valid;
}
void Audio::stopPlay(){bool was=running()||starting();auto c=p->connections;auto s=p->initial;stop();p->songEnabled=false;p->songPosition=0;std::vector<Stereo>{}.swap(p->song);if(was)start(c,s);}
}
