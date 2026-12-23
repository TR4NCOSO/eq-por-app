// Native channel editor with immediate, validated audio updates. Included inside the main translation unit.
HWND editor=nullptr; int editIndex=0;
namespace {
constexpr int EQ_APPLY=1, EQ_CLOSE=2, EqLimiterLabel=2601;
struct EqAdjuster {
 int field;
 double minimum,maximum;
 bool logarithmic,rotary;
 int position(double value)const{
  const double fraction=logarithmic?log(value/minimum)/log(maximum/minimum):(value-minimum)/(maximum-minimum);
  return int(lround(std::clamp(fraction,0.,1.)*1000));
 }
 float value(int position)const{
  const double fraction=position/1000.;
  const double raw=logarithmic?minimum*pow(maximum/minimum,fraction):minimum+(maximum-minimum)*fraction;
  const double precision=maximum>=1000?1.:10.;
  return float(std::clamp(round(raw*precision)/precision,minimum,maximum));
 }
};
struct EqEditorState {
 Strip draft{}; int tab=0, curveBus=-1; bool syncing=false;
 int color=0; std::wstring name; bool feedbackError=false; HBRUSH background=nullptr,editBackground=nullptr,panelBackground=nullptr;
 ULONGLONG limiterSeen=0;
 std::vector<EqAdjuster> adjusters;
 HWND controls[128]{}; int ids[128]{}, count=0; HFONT font=nullptr,bold=nullptr;
};
constexpr int eqHz[10]={31,62,125,250,500,1000,2000,4000,8000,16000};
const wchar_t* eqHzText[10]={L"31",L"62",L"125",L"250",L"500",L"1k",L"2k",L"4k",L"8k",L"16k"};
std::wstring eqNumber(float value){char buffer[64];auto result=std::to_chars(buffer,buffer+sizeof(buffer),value);if(result.ec!=std::errc{})return L"0";return std::wstring(buffer,result.ptr);}
HWND eqControl(HWND h,EqEditorState* st,const wchar_t* cls,const std::wstring& text,DWORD style,int id,int x,int y,int w,int ht,bool bold=false){
 if(!wcscmp(cls,L"BUTTON")&&(id==1||id==2||id==2700||(id>=2100&&id<=2103)))style=(style&~DWORD(BS_TYPEMASK))|BS_OWNERDRAW;
 HWND c=CreateWindowExW(0,cls,text.c_str(),WS_CHILD|WS_VISIBLE|style,x,y,w,ht,h,(HMENU)(INT_PTR)id,instance,nullptr);
 if(c){SendMessageW(c,WM_SETFONT,(WPARAM)(bold?st->bold:st->font),TRUE);if(st->count<128){st->controls[st->count]=c;st->ids[st->count++]=id;}} return c;
}
HWND eqLabel(HWND h,EqEditorState* st,const wchar_t* text,int x,int y,int w,int ht=22,bool bold=false){return eqControl(h,st,L"STATIC",text,SS_LEFT,0,x,y,w,ht,bold);}
HWND eqEdit(HWND h,EqEditorState* st,int id,const std::wstring& value,int x,int y,int w=82){HWND c=eqControl(h,st,L"EDIT",value,ES_AUTOHSCROLL|WS_TABSTOP|(id==2400?ES_LEFT:ES_CENTER),id,x+5,y+5,w-10,18);SendMessageW(c,EM_SETLIMITTEXT,id==2400?128:32,0);return c;}
HWND eqCheck(HWND h,EqEditorState* st,int id,const wchar_t* text,bool checked,int x,int y,int w=180){HWND c=eqControl(h,st,L"BUTTON",text,BS_AUTOCHECKBOX|WS_TABSTOP,id,x,y,w,24);SendMessageW(c,BM_SETCHECK,checked?BST_CHECKED:BST_UNCHECKED,0);return c;}
HWND eqCombo(HWND h,EqEditorState* st,int id,const std::vector<std::wstring>& options,int sel,int x,int y,int w,int height=100){HWND c=eqControl(h,st,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_TABSTOP,id,x,y,w,height);for(auto& o:options)SendMessageW(c,CB_ADDSTRING,0,(LPARAM)o.c_str());SendMessageW(c,CB_SETCURSEL,sel,0);return c;}
void eqShowPage(HWND h,EqEditorState* st){for(int n=0;n<st->count;n++){int id=st->ids[n];bool show=true;if(id>=1000&&id<1200)show=st->tab==0;if(id>=1300&&id<1700)show=st->tab==1;if((id>=2201&&id<2400))show=st->tab==2;if(id==1200||id==2000||id==2001||id==2002||id==2003||id==2400||id==2401||id==2500||id==2600)show=true;ShowWindow(st->controls[n],show?SW_SHOW:SW_HIDE);}InvalidateRect(h,nullptr,FALSE);}
double eqResponse(const Strip& s,double hz){
 double db=s.preamp;
 const double w=6.283185307179586*hz/Rate;
 const double cos1=cos(w),sin1=sin(w),cos2=cos(2*w),sin2=sin(2*w);
 for(const auto& c:s.coeff){
  if(c.b0==1&&c.b1==0&&c.b2==0)continue;
  const double nr=c.b0+c.b1*cos1+c.b2*cos2,ni=-c.b1*sin1-c.b2*sin2;
  const double dr=1+c.a1*cos1+c.a2*cos2,di=-c.a1*sin1-c.a2*sin2;
  db+=10*log10(std::max(1e-20,(nr*nr+ni*ni)/(dr*dr+di*di)));
 }
 return db;
}
constexpr int EqGraphLeft=84,EqGraphWidth=850,EqGraphTop=158,EqGraphHalfHeight=45;
int eqFrequencyOffset(double hz){return int(lround(log(hz/20)/log(1000.)*EqGraphWidth));}
struct EqCurve {
 std::array<double,EqGraphWidth+1> gains{};
 double center=0,halfRange=12;
 int y(int pixel)const{return EqGraphTop+EqGraphHalfHeight-int(lround((gains[pixel]-center)*EqGraphHalfHeight/halfRange));}
};
EqCurve eqBuildCurve(Strip source,const Strip* selectedBus){
 prepare(source);
 Strip bus;
 if(selectedBus){bus=*selectedBus;prepare(bus);}
 EqCurve curve;
 curve.center=source.preamp+(selectedBus?bus.preamp:0.);
 double maxDeviation=0;
 for(int x=0;x<=EqGraphWidth;x++){
  const double hz=20*pow(1000.,double(x)/EqGraphWidth);
  curve.gains[x]=eqResponse(source,hz)+(selectedBus?eqResponse(bus,hz):0.);
  maxDeviation=std::max(maxDeviation,std::fabs(curve.gains[x]-curve.center));
 }
 curve.halfRange=std::max(12.,std::ceil((maxDeviation+2.)/6.)*6.);
 return curve;
}
std::wstring eqGraphLabel(double value){
 auto label=eqNumber(float(std::round(value*10.)/10.));
 std::replace(label.begin(),label.end(),L'.',L',');
 if(value>.05)label.insert(label.begin(),L'+');
 else if(label.front()==L'-')label.front()=L'−';
 return label;
}
int eqLimiterIndex(const Settings& effective,const Metrics& meters,int index,int curveBus){
 if(index>=Sources)return index;
 int strongest=index;
 const auto& source=effective.source[index];
 const bool solo=hasSolo(effective);
 for(int b=0;b<Buses;b++){
  if(curveBus>=0&&curveBus!=b)continue;
  if(routeOpen(source,index,b,solo)&&effective.bus[b].enabled&&!effective.bus[b].mute&&
     meters.reduction[Sources+b]>meters.reduction[strongest])strongest=Sources+b;
 }
 return strongest;
}
void eqUpdateLimiter(HWND h,EqEditorState& st){
 const auto now=GetTickCount64();
 const bool running=audio.running();
 std::wstring text;
 if(running){
  const auto meters=audio.metrics();
  const int index=eqLimiterIndex(settingsForAudio(),meters,editIndex,st.curveBus);
  const float amount=meters.reduction[index];
  if(amount<.055f&&now-st.limiterSeen<800)return;
  if(amount>=.055f){
   st.limiterSeen=now;
   const auto db=int(std::lround(-20.f*std::log10(std::max(1.f-amount,1e-6f))));
   text=L"Limitador";
   if(index>=Sources)text+=L" em "+std::wstring(busName[index-Sources]);
   text+=L" reduzindo "+std::to_wstring(db)+L" dB. Reduza a pré-amplificação se persistir.";
  }
 }
 wchar_t previous[160]{};
 GetDlgItemTextW(h,EqLimiterLabel,previous,160);
 if(text!=previous)SetDlgItemTextW(h,EqLimiterLabel,text.c_str());
}
void eqSetText(HWND h,int id,const std::wstring& t){SetDlgItemTextW(h,id,t.c_str());}
void eqSetStatus(HWND h,const std::wstring& t,bool error=true){auto* state=(EqEditorState*)GetWindowLongPtrW(h,GWLP_USERDATA);if(state)state->feedbackError=error;eqSetText(h,2600,t);}
bool eqRead(HWND h,int id,double lo,double hi,double& out){wchar_t b[128]{};GetDlgItemTextW(h,id,b,128);for(wchar_t* p=b;*p;p++)if(*p==L',')*p=L'.';wchar_t* end=nullptr;out=wcstod(b,&end);bool converted=end!=b;while(end&&iswspace(*end))end++;return converted&&end&&!*end&&std::isfinite(out)&&out>=lo&&out<=hi;}
void eqPreviewDraft(HWND h,EqEditorState* st){
 double value;
 if(st->tab==0)for(int i=0;i<10;i++)if(eqRead(h,1000+i,-12,12,value))st->draft.eq[i]=float(value);
 if(st->tab==1)for(int i=0;i<6;i++){auto& p=st->draft.peq[i];if(eqRead(h,1300+i,10,23520,value))p.hz=float(value);if(eqRead(h,1400+i,-12,12,value))p.db=float(value);if(eqRead(h,1500+i,.1,20,value))p.q=float(value);p.enabled=SendDlgItemMessageW(h,1200+i,BM_GETCHECK,0,0)==BST_CHECKED;int type=int(SendDlgItemMessageW(h,1600+i,CB_GETCURSEL,0,0));if(type>=0&&type<=2)p.type=type;}
 if(eqRead(h,2200,-24,24,value))st->draft.preamp=float(value);
 if(st->tab==2){if(editIndex<Sources){if(eqRead(h,2201,-100,100,value))st->draft.pan=float(value)/100;for(int b=0;b<Buses;b++)if(eqRead(h,2300+b,-60,12,value))st->draft.sendDb[b]=float(value);}if(editIndex<3){if(eqRead(h,2202,1,10,value))st->draft.compressor=float(value);if(eqRead(h,2203,-90,0,value))st->draft.gate=float(value);}if((editIndex<3||editIndex>=Sources)&&eqRead(h,2204,-24,0,value))st->draft.ceiling=float(value);}
 st->draft.graphic=SendDlgItemMessageW(h,2000,BM_GETCHECK,0,0)==BST_CHECKED;st->draft.parametric=SendDlgItemMessageW(h,2001,BM_GETCHECK,0,0)==BST_CHECKED;st->draft.enabled=SendDlgItemMessageW(h,2002,BM_GETCHECK,0,0)==BST_CHECKED;st->draft.bypass=SendDlgItemMessageW(h,2003,BM_GETCHECK,0,0)==BST_CHECKED;
}
// Publish only the changed control. Incomplete text keeps its last valid value;
// it must not block another band or overwrite concurrent fader/routing changes.
bool eqLiveChange(HWND h,EqEditorState* st,int id){
 if(st->syncing)return false;
 if(fileBusy){eqSetStatus(h,L"Aguarde o carregamento do WAV para ajustar o áudio.");return false;}
 auto& live=strip(editIndex);auto& draft=st->draft;bool changed=false,handled=true;double v=0;
 auto set=[&](auto& current,auto& pending,auto value){changed|=current!=value;current=value;pending=value;};
 auto read=[&](double lo,double hi){if(eqRead(h,id,lo,hi,v))return true;eqSetStatus(h,L"Valor incompleto ou fora do intervalo. Mantido o último ajuste válido.");return false;};
 if(id>=1000&&id<1010){if(!read(-12,12))return false;int i=id-1000;set(live.eq[i],draft.eq[i],float(v));}
 else if(id>=3000&&id<3000+MicParamCount&&editIndex<3){int k=id-3000;if(!read(MicMin[k],MicMax[k]))return false;set(live.mic[k],draft.mic[k],float(v));}
 else if(id==2200){if(!read(-24,24))return false;set(live.preamp,draft.preamp,float(v));}
 else if(id>=1300&&id<1306){if(!read(10,23520))return false;int i=id-1300;set(live.peq[i].hz,draft.peq[i].hz,float(v));}
 else if(id>=1400&&id<1406){if(!read(-12,12))return false;int i=id-1400;set(live.peq[i].db,draft.peq[i].db,float(v));}
 else if(id>=1500&&id<1506){if(!read(.1,20))return false;int i=id-1500;set(live.peq[i].q,draft.peq[i].q,float(v));}
 else if(id>=1600&&id<1606){int type=int(SendDlgItemMessageW(h,id,CB_GETCURSEL,0,0));if(type<0||type>2)return false;int i=id-1600;set(live.peq[i].type,draft.peq[i].type,type);}
 else if(id>=1200&&id<1206){int i=id-1200;set(live.peq[i].enabled,draft.peq[i].enabled,SendDlgItemMessageW(h,id,BM_GETCHECK,0,0)==BST_CHECKED);}
 else if(id>=2000&&id<=2003){bool value=SendDlgItemMessageW(h,id,BM_GETCHECK,0,0)==BST_CHECKED;switch(id){case 2000:set(live.graphic,draft.graphic,value);break;case 2001:set(live.parametric,draft.parametric,value);break;case 2002:set(live.enabled,draft.enabled,value);break;case 2003:set(live.bypass,draft.bypass,value);break;}}
 else if(id==2201&&editIndex<Sources){if(!read(-100,100))return false;set(live.pan,draft.pan,float(v)/100);}
 else if(id==2202&&editIndex<3){if(!read(1,10))return false;set(live.compressor,draft.compressor,float(v));}
 else if(id==2203&&editIndex<3){if(!read(-90,0))return false;set(live.gate,draft.gate,float(v));}
 else if(id==2204&&(editIndex<3||editIndex>=Sources)){if(!read(-24,0))return false;set(live.ceiling,draft.ceiling,float(v));}
 else if(id>=2300&&id<2300+Buses&&editIndex<Sources){if(!read(-60,12))return false;int b=id-2300;set(live.sendDb[b],draft.sendDb[b],float(v));}
 else if(id==2700){for(int i=0;i<10;i++)set(live.eq[i],draft.eq[i],0.f);}
 else if(id==2400&&editIndex<Sources){wchar_t name[129]{};GetDlgItemTextW(h,id,name,129);if(!name[0])return false;changed=names[editIndex]!=name;names[editIndex]=name;st->name=name;}
 else if(id==2401&&editIndex<Sources){int color=int(SendDlgItemMessageW(h,id,CB_GETCURSEL,0,0));if(color<0||color>4)return false;changed=channelColors[editIndex]!=color;channelColors[editIndex]=color;st->color=color;}
 else handled=false;
 if(!handled)return false;
 if(changed){if(id!=2400&&id!=2401){presets[editIndex]=5;customPresetNames[editIndex].clear();}push();}
 eqSetStatus(h,L"Ajustes em tempo real. As alterações já estão aplicadas.",false);return true;
}
constexpr int EqSliderOffset=4000;
const EqAdjuster* eqAdjuster(EqEditorState* st,int field){
 for(const auto& adjuster:st->adjusters)if(adjuster.field==field)return &adjuster;
 return nullptr;
}
void eqSyncAdjuster(HWND h,EqEditorState* st,int field){
 const auto* adjuster=eqAdjuster(st,field);
 double value=0;
 if(adjuster&&eqRead(h,field,adjuster->minimum,adjuster->maximum,value))
  SendDlgItemMessageW(h,field+EqSliderOffset,TBM_SETPOS,TRUE,adjuster->position(value));
}
LRESULT CALLBACK eqRotaryProc(HWND control,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data){
 if(msg==WM_LBUTTONDOWN){
  SetFocus(control);SetCapture(control);
  POINT cursor{};GetCursorPos(&cursor);
  SetWindowSubclass(control,eqRotaryProc,1,DWORD_PTR(cursor.y));
  return 0;
 }
 if(msg==WM_LBUTTONUP&&GetCapture()==control){ReleaseCapture();return 0;}
 if((msg==WM_MOUSEMOVE&&GetCapture()==control)||msg==WM_MOUSEWHEEL){
  int delta=GET_WHEEL_DELTA_WPARAM(wp)/WHEEL_DELTA*25;
  if(msg==WM_MOUSEMOVE){
   POINT cursor{};GetCursorPos(&cursor);
   delta=(int(data)-cursor.y)*5;
   SetWindowSubclass(control,eqRotaryProc,1,DWORD_PTR(cursor.y));
  }
  if(delta){
   int position=int(SendMessageW(control,TBM_GETPOS,0,0));
   SendMessageW(control,TBM_SETPOS,TRUE,std::clamp(position+delta,0,1000));
   SendMessageW(GetParent(control),WM_HSCROLL,TB_THUMBTRACK,LPARAM(control));
  }
  return 0;
 }
 return DefSubclassProc(control,msg,wp,lp);
}
void eqAdjustment(HWND h,EqEditorState* st,int field,float value,double minimum,double maximum,
 int x,int y,int barWidth,int editWidth,bool logarithmic=false,bool rotary=false){
 st->adjusters.push_back({field,minimum,maximum,logarithmic,rotary});
 HWND bar=eqControl(h,st,TRACKBAR_CLASSW,L"",TBS_NOTICKS|WS_TABSTOP,field+EqSliderOffset,x,y,barWidth,rotary?40:24);
 SendMessageW(bar,TBM_SETRANGE,TRUE,MAKELONG(0,1000));
 SendMessageW(bar,TBM_SETPOS,TRUE,st->adjusters.back().position(value));
 SendMessageW(bar,TBM_SETLINESIZE,0,5);
 SendMessageW(bar,TBM_SETPAGESIZE,0,50);
 if(rotary)SetWindowSubclass(bar,eqRotaryProc,1,0);
 eqEdit(h,st,field,eqNumber(value),x+barWidth+4,y+(rotary?7:-2),editWidth);
}
void eqFilterFields(HWND h){for(int i=0;i<6;i++){HWND gain=GetDlgItem(h,1400+i);if(gain){bool enabled=SendDlgItemMessageW(h,1600+i,CB_GETCURSEL,0,0)==0;EnableWindow(gain,enabled);if(HWND bar=GetDlgItem(h,1400+i+EqSliderOffset))EnableWindow(bar,enabled);}}}
// Fixed 980 x 720 client layout, shared by microphone, sound and bus editors.
void eqPanel(HDC dc,int left,int top,int right,int bottom){
 HBRUSH fill=CreateSolidBrush(RGB(43,65,82));HPEN edge=CreatePen(PS_SOLID,1,RGB(83,115,136));auto ob=SelectObject(dc,fill);auto op=SelectObject(dc,edge);RoundRect(dc,left,top,right,bottom,16,16);SelectObject(dc,op);SelectObject(dc,ob);DeleteObject(edge);DeleteObject(fill);
}
void eqPaintGraph(HWND h,HDC dc,EqEditorState* st){
 eqPanel(dc,16,112,964,286);eqPanel(dc,16,298,964,556);eqPanel(dc,16,568,964,626);
 HBRUSH grip=CreateSolidBrush(RGB(140,173,194));auto oldGrip=SelectObject(dc,grip);auto gripPen=SelectObject(dc,GetStockObject(NULL_PEN));for(int top:{124,310})for(int row=0;row<3;row++)for(int col=0;col<3;col++)Ellipse(dc,30+col*5,top+row*5,33+col*5,top+3+row*5);SelectObject(dc,gripPen);SelectObject(dc,oldGrip);DeleteObject(grip);
 constexpr int graphRight=EqGraphLeft+EqGraphWidth,graphBottom=EqGraphTop+2*EqGraphHalfHeight;
 RECT graph{EqGraphLeft,EqGraphTop,graphRight,graphBottom};FillRect(dc,&graph,st->editBackground);auto oldFont=SelectObject(dc,st->font);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(224,236,244));
 eqPreviewDraft(h,st);
 const bool includeBus=editIndex<Sources&&st->curveBus>=0&&st->curveBus<Buses;
 const auto responseCurve=eqBuildCurve(st->draft,includeBus?&settings.bus[st->curveBus]:nullptr);
 for(int i=0;i<3;i++){
  const int y=EqGraphTop+i*EqGraphHalfHeight;
  const auto label=eqGraphLabel(responseCurve.center+(1-i)*responseCurve.halfRange);
  RECT r{22,y-10,77,y+12};DrawTextW(dc,label.c_str(),-1,&r,DT_RIGHT|DT_SINGLELINE);
 }
 const int frequencies[]={20,100,1000,10000,20000};const wchar_t* labels[]={L"20 Hz",L"100 Hz",L"1 kHz",L"10 kHz",L"20 kHz"};
 for(int i=0;i<5;i++){int x=EqGraphLeft+eqFrequencyOffset(frequencies[i]);RECT r{x-35,254,x+35,277};if(i==0)r={72,254,142,277};if(i==4)r={895,254,960,277};DrawTextW(dc,labels[i],-1,&r,DT_CENTER|DT_SINGLELINE);}
 // Tint under the calculated response; no acoustic measurement is implied.
 POINT area[EqGraphWidth+3]{};area[0]={EqGraphLeft,graphBottom};for(int x=0;x<=EqGraphWidth;x++)area[x+1]={EqGraphLeft+x,responseCurve.y(x)};area[EqGraphWidth+2]={graphRight,graphBottom};
 HBRUSH tint=CreateSolidBrush(RGB(43,81,86));auto ob=SelectObject(dc,tint);auto oldPen=SelectObject(dc,GetStockObject(NULL_PEN));Polygon(dc,area,EqGraphWidth+3);SelectObject(dc,oldPen);SelectObject(dc,ob);DeleteObject(tint);
 // Keep the grid readable over the filled area.
 HPEN grid=CreatePen(PS_SOLID,1,RGB(65,92,111));oldPen=SelectObject(dc,grid);
 for(int i=0;i<3;i++){int y=EqGraphTop+i*EqGraphHalfHeight;MoveToEx(dc,EqGraphLeft,y,nullptr);LineTo(dc,graphRight,y);}
 for(int hz:frequencies){int x=EqGraphLeft+eqFrequencyOffset(hz);MoveToEx(dc,x,EqGraphTop,nullptr);LineTo(dc,x,graphBottom);}
 SelectObject(dc,oldPen);DeleteObject(grid);
 HPEN curve=CreatePen(PS_SOLID,2,RGB(125,248,181));oldPen=SelectObject(dc,curve);
 Polyline(dc,area+1,EqGraphWidth+1);
 HBRUSH dot=CreateSolidBrush(RGB(125,248,181));ob=SelectObject(dc,dot);for(int hz:eqHz){const int pixel=eqFrequencyOffset(hz),x=EqGraphLeft+pixel,y=responseCurve.y(pixel);Ellipse(dc,x-4,y-4,x+5,y+5);}SelectObject(dc,ob);DeleteObject(dot);SelectObject(dc,oldPen);DeleteObject(curve);
 if(st->tab==0){grid=CreatePen(PS_SOLID,1,RGB(95,125,143));oldPen=SelectObject(dc,grid);MoveToEx(dc,94,421,nullptr);LineTo(dc,948,421);SelectObject(dc,oldPen);DeleteObject(grid);}
 if(st->tab>=1){
  grid=CreatePen(PS_SOLID,1,RGB(70,99,117));oldPen=SelectObject(dc,grid);
  if(st->tab==3){
   for(int x:{250,480,710}){MoveToEx(dc,x,347,nullptr);LineTo(dc,x,535);}
  }else if(st->tab==1){
   for(int y:{334,358,525}){MoveToEx(dc,32,y,nullptr);LineTo(dc,948,y);}
  }else if(editIndex<Sources){
   for(int y:{347,421}){MoveToEx(dc,32,y,nullptr);LineTo(dc,948,y);}
  }
  SelectObject(dc,oldPen);DeleteObject(grid);
 }
 // Draw rounded field frames around the native editable text surfaces.
 HBRUSH field=CreateSolidBrush(RGB(50,74,93));HPEN border=CreatePen(PS_SOLID,1,RGB(99,132,155));auto fieldBrush=SelectObject(dc,field);auto fieldPen=SelectObject(dc,border);
 for(int n=0;n<st->count;n++){HWND c=st->controls[n];wchar_t kind[16]{};GetClassNameW(c,kind,16);if(_wcsicmp(kind,L"EDIT")||!IsWindowVisible(c))continue;RECT bounds{};GetWindowRect(c,&bounds);MapWindowPoints(nullptr,h,(POINT*)&bounds,2);int controlId=GetDlgCtrlID(c);InflateRect(&bounds,5,controlId>=3000&&controlId<3000+MicParamCount?3:5);RoundRect(dc,bounds.left,bounds.top,bounds.right,bounds.bottom,10,10);}
 SelectObject(dc,fieldPen);SelectObject(dc,fieldBrush);DeleteObject(border);DeleteObject(field);SelectObject(dc,oldFont);
}
void eqDrawButton(const DRAWITEMSTRUCT& item,EqEditorState* st){
 bool tab=item.CtlID>=2100&&item.CtlID<=2103;bool selected=tab&&int(item.CtlID)-2100==st->tab;bool apply=item.CtlID==EQ_APPLY;bool pressed=(item.itemState&ODS_SELECTED)!=0;
 COLORREF bg=(apply||selected)?RGB(125,248,181):RGB(56,80,99);if(pressed)bg=RGB(47,82,83);
 HBRUSH buttonBrush=CreateSolidBrush(bg);HPEN edge=CreatePen(PS_SOLID,1,selected?RGB(125,248,181):RGB(99,132,155));auto oldBrush=SelectObject(item.hDC,buttonBrush);auto oldPen=SelectObject(item.hDC,edge);RoundRect(item.hDC,item.rcItem.left,item.rcItem.top,item.rcItem.right,item.rcItem.bottom,8,8);SelectObject(item.hDC,oldPen);SelectObject(item.hDC,oldBrush);DeleteObject(edge);DeleteObject(buttonBrush);
 auto oldFont=SelectObject(item.hDC,(selected||apply)?st->bold:st->font);SetTextColor(item.hDC,(apply||selected)?RGB(18,43,35):RGB(239,245,250));SetBkMode(item.hDC,TRANSPARENT);wchar_t label[128]{};GetWindowTextW(item.hwndItem,label,128);RECT area=item.rcItem;InflateRect(&area,-6,-3);DrawTextW(item.hDC,label,-1,&area,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);if(item.itemState&ODS_FOCUS){InflateRect(&area,-2,-2);DrawFocusRect(item.hDC,&area);}SelectObject(item.hDC,oldFont);
}
bool eqValidatePage(HWND h,EqEditorState* st){double v;if(st->tab==3){for(int k=0;k<MicParamCount;k++)if(!eqRead(h,3000+k,MicMin[k],MicMax[k],v)){eqSetStatus(h,L"Corrija o campo de voz fora do intervalo indicado.");return false;}}if(!eqRead(h,2200,-24,24,v)){eqSetStatus(h,L"Pré-amplificação inválida: −24 a +24 dB.");return false;}if(st->tab==0){for(int i=0;i<10;i++)if(!eqRead(h,1000+i,-12,12,v)){eqSetStatus(h,L"Corrija as bandas: valores entre −12 e +12 dB antes de trocar de aba.");return false;}}if(st->tab==1){for(int i=0;i<6;i++)if(!eqRead(h,1300+i,10,23520,v)||!eqRead(h,1400+i,-12,12,v)||!eqRead(h,1500+i,.1,20,v)||SendDlgItemMessageW(h,1600+i,CB_GETCURSEL,0,0)<0){eqSetStatus(h,L"Corrija os campos dos filtros antes de trocar de aba.");return false;}}if(st->tab==2){if(!eqRead(h,2200,-24,24,v)){eqSetStatus(h,L"Corrija o pré-amplificador antes de trocar de aba.");return false;}if(editIndex<Sources){if(!eqRead(h,2201,-100,100,v)){eqSetStatus(h,L"Corrija o pan antes de trocar de aba.");return false;}for(int b=0;b<Buses;b++)if(!eqRead(h,2300+b,-60,12,v)){eqSetStatus(h,L"Corrija os envios antes de trocar de aba.");return false;}}if(editIndex<3&&(!eqRead(h,2202,1,10,v)||!eqRead(h,2203,-90,0,v))){eqSetStatus(h,L"Corrija compressor e gate antes de trocar de aba.");return false;}if((editIndex<3||editIndex>=Sources)&&!eqRead(h,2204,-24,0,v)){eqSetStatus(h,L"Corrija o limiter antes de trocar de aba.");return false;}}return true;}
void eqUpdateBand(HWND h,EqEditorState* st,int i){if(st->syncing)return;double v;if(eqRead(h,1000+i,-12,12,v)){st->draft.eq[i]=(float)v;SendMessageW(GetDlgItem(h,1100+i),TBM_SETPOS,TRUE,(LPARAM)lround(-v*10));InvalidateRect(GetDlgItem(h,1100+i),nullptr,FALSE);InvalidateRect(h,nullptr,FALSE);}}
void eqBuild(HWND h,EqEditorState* st){
 st->adjusters.clear();
 // Rebuild page controls after harvesting the active page, so tab changes keep drafts.
 if(st->count){auto& d=st->draft;double v;for(int i=0;i<10;i++)if(eqRead(h,1000+i,-12,12,v))d.eq[i]=(float)v;
  for(int i=0;i<6;i++){if(eqRead(h,1300+i,10,23520,v))d.peq[i].hz=(float)v;if(eqRead(h,1400+i,-12,12,v))d.peq[i].db=(float)v;if(eqRead(h,1500+i,.1,20,v))d.peq[i].q=(float)v;HWND c=GetDlgItem(h,1200+i);if(c)d.peq[i].enabled=SendMessageW(c,BM_GETCHECK,0,0)==BST_CHECKED;c=GetDlgItem(h,1600+i);if(c){int n=(int)SendMessageW(c,CB_GETCURSEL,0,0);if(n>=0)d.peq[i].type=n;}}
  if(eqRead(h,2200,-24,24,v))d.preamp=(float)v;if(eqRead(h,2201,-100,100,v))d.pan=(float)v/100;if(eqRead(h,2202,1,10,v))d.compressor=(float)v;if(eqRead(h,2203,-90,0,v))d.gate=(float)v;if(eqRead(h,2204,-24,0,v))d.ceiling=(float)v;for(int b=0;b<Buses;b++)if(eqRead(h,2300+b,-60,12,v))d.sendDb[b]=(float)v;
  auto check=[&](int id,bool& flagValue){HWND c=GetDlgItem(h,id);if(c)flagValue=SendMessageW(c,BM_GETCHECK,0,0)==BST_CHECKED;};check(2000,d.graphic);check(2001,d.parametric);check(2002,d.enabled);check(2003,d.bypass);
  if(editIndex<Sources){wchar_t nm[129]{};GetDlgItemTextW(h,2400,nm,129);st->name=nm;int color=(int)SendDlgItemMessageW(h,2401,CB_GETCURSEL,0,0);if(color>=0)st->color=color;}
 }
 st->syncing=true;EnumChildWindows(h,[](HWND c,LPARAM){DestroyWindow(c);return TRUE;},0);st->count=0;auto& s=st->draft;
 eqLabel(h,st,L"Equalizador",24,12,210,27,true);
 const auto context=editIndex<Sources?names[editIndex]:std::wstring(busName[editIndex-Sources]);eqLabel(h,st,context.c_str(),24,40,235,22);
 if(editIndex<Sources){eqLabel(h,st,L"Nome da faixa",275,6,190,18);eqEdit(h,st,2400,st->name,275,27,190);eqLabel(h,st,L"Cor",485,6,145,18);eqCombo(h,st,2401,{L"Cor por função",L"Menta",L"Coral",L"Azul suave",L"Âmbar suave"},st->color,485,27,145,150);}
 eqCheck(h,st,2002,L"Canal ativo",s.enabled,650,14,140);eqCheck(h,st,2003,L"Ignorar EQ e dinâmica",s.bypass,790,14,180);
 const wchar_t* tabs[]={L"Equalizador",L"Filtros",L"Mixagem",L"Voz e ruído"};int tabCount=editIndex<3?4:3,tabStep=editIndex<3?134:178,tabWidth=editIndex<3?126:168;for(int i=0;i<tabCount;i++)eqControl(h,st,L"BUTTON",tabs[i],BS_PUSHBUTTON|WS_TABSTOP,2100+i,18+i*tabStep,69,tabWidth,32,i==st->tab);
 eqCheck(h,st,2000,L"EQ gráfico ativo",s.graphic,560,73,180);eqCheck(h,st,2001,L"EQ paramétrico ativo",s.parametric,745,73,220);
 if(st->tab==0){
  eqLabel(h,st,L"Bandas",54,309,100,26,true);eqLabel(h,st,L"Arraste para ajustar",160,313,230);
  eqLabel(h,st,L"+12 dB",28,354,58);eqLabel(h,st,L"0 dB",40,412,45);eqLabel(h,st,L"−12 dB",28,478,58);
  for(int i=0;i<10;i++){int x=112+i*85;eqControl(h,st,L"STATIC",eqHzText[i],SS_CENTER,0,x,493,62,22);eqEdit(h,st,1000+i,eqNumber(s.eq[i]),x,518,62);HWND slider=eqControl(h,st,TRACKBAR_CLASSW,L"",TBS_VERT|TBS_NOTICKS|WS_TABSTOP,1100+i,x+13,349,36,145);SendMessageW(slider,TBM_SETRANGE,TRUE,MAKELONG(-120,120));SendMessageW(slider,TBM_SETPAGESIZE,0,10);SendMessageW(slider,TBM_SETPOS,TRUE,lround(-s.eq[i]*10));}
  eqLabel(h,st,L"Hz",35,520,40);
 }
 if(st->tab==1){
  eqLabel(h,st,L"Filtros paramétricos",32,308,340,24,true);
  eqLabel(h,st,L"Marque EQ paramétrico ativo para aplicar os filtros.",508,311,432,22);
  eqLabel(h,st,L"Filtro",32,339,125,21,true);
  eqLabel(h,st,L"Tipo",177,339,180,21,true);
  eqLabel(h,st,L"Frequência (Hz)",414,339,172,21,true);
  eqLabel(h,st,L"Ganho (dB)",611,339,135,21,true);
  eqLabel(h,st,L"Largura (Q)",797,339,130,21,true);
  for(int i=0;i<6;i++){
   int y=363+i*27;
   auto& p=s.peq[i];
   eqCheck(h,st,1200+i,(L"Filtro "+std::to_wstring(i+1)).c_str(),p.enabled,32,y,120);
   eqCombo(h,st,1600+i,{L"Pico",L"Corta-agudos",L"Corta-graves"},std::clamp(p.type,0,2),177,y,205);
   eqAdjustment(h,st,1300+i,p.hz,10,23520,414,y,86,74,true);
   eqAdjustment(h,st,1400+i,p.db,-12,12,611,y,77,61);
   eqAdjustment(h,st,1500+i,p.q,.1,20,797,y,74,61);
  }
  eqLabel(h,st,L"Q de 0,1 a 20. Valores menores afetam uma faixa mais ampla.",32,531,870,20);
 }

 if(st->tab==2){
  const bool source=editIndex<Sources;
  eqLabel(h,st,source?L"Posição estéreo":L"Nível de saída",32,309,280,24,true);
  if(source){
   eqLabel(h,st,L"Pan (−100 E a +100 D)",352,311,250);
   eqAdjustment(h,st,2201,s.pan*100,-100,100,612,302,40,70,false,true);
   eqLabel(h,st,L"Ganho por envio (dB)",32,359,300,24,true);
   for(int b=0;b<Buses;b++){
    int x=32+b*184;
    eqLabel(h,st,busName[b],x,393,42,22,true);
    eqAdjustment(h,st,2300+b,s.sendDb[b],-60,12,x+35,389,80,57);
   }
  }else eqLabel(h,st,L"Use a pré-amplificação abaixo para ajustar o ganho do bus.",32,346,800,22);
  if(editIndex<3){
   eqLabel(h,st,L"Dinâmica do microfone",32,430,280,24,true);
   eqLabel(h,st,L"Compressor (1–10:1)",32,463,280);
   eqAdjustment(h,st,2202,s.compressor,1,10,32,483,40,69,false,true);
   eqLabel(h,st,L"Gate (−90 a 0 dB)",342,463,270);
   eqAdjustment(h,st,2203,s.gate,-90,0,342,483,40,69,false,true);
  }
  if(editIndex<3||!source){
   const int x=source?652:32,y=source?463:400;
   eqLabel(h,st,L"Limiter (−24 a 0 dB)",x,y,270);
   eqAdjustment(h,st,2204,s.ceiling,-24,0,x,y+20,40,69,false,true);
  }
 }
 if(st->tab==3&&editIndex<3){
  eqLabel(h,st,L"Processamento da voz",32,309,330,24,true);
  eqCombo(h,st,3100,{L"Escolher preset de voz…",L"Voz natural",L"Chamada limpa",L"Rádio / presença",L"Restaurar voz neutra"},0,700,306,244,180);
  struct VoiceField {int parameter; const wchar_t* label;};
  const VoiceField noise[]={{NoiseFloor,L"Piso (dB)"},{NoiseReduction,L"Redução (dB)"},{ExpandRatio,L"Expansão (x:1)"},{GateAttack,L"Ataque (ms)"},{GateHold,L"Espera (ms)"},{GateRelease,L"Soltura (ms)"}};
  const VoiceField comp[]={{CompThreshold,L"Limiar (dB)"},{CompAttack,L"Ataque (ms)"},{CompRelease,L"Soltura (ms)"},{CompKnee,L"Joelho (dB)"},{CompMakeup,L"Reposição (dB)"}};
  const VoiceField filters[]={{Highpass,L"Corte grave (Hz)"},{Lowpass,L"Corte agudo (Hz)"},{DeessFrequency,L"De-esser (Hz)"},{DeessThreshold,L"Limiar (dB)"},{DeessAmount,L"Redução (dB)"}};
  const VoiceField mix[]={{Saturation,L"Saturação (%)"},{MicMix,L"Efeitos (%)"}};
  auto group=[&](int x,const wchar_t* title,const auto& fields){
   eqLabel(h,st,title,x,345,208,24,true);
   int y=374;
   for(const auto& field:fields){
    eqLabel(h,st,field.label,x,y+3,108,20);
    eqAdjustment(h,st,3000+field.parameter,s.mic[field.parameter],MicMin[field.parameter],MicMax[field.parameter],x+108,y,52,49);
    y+=27;
   }
  };
  group(32,L"Ruído e gate",noise);
  group(262,L"Compressor",comp);
  group(492,L"Filtros e de-esser",filters);
  group(722,L"Acabamento",mix);
  eqLabel(h,st,L"0 Hz desliga os filtros de corte.",492,516,214,21);
 }
 eqLabel(h,st,st->tab==3?L"Curva do EQ (dB)":L"Curva do som (dB)",54,123,220,25,true);if(editIndex<Sources)eqCombo(h,st,2500,{L"Só esta faixa",L"Com A1",L"Com A2",L"Com A3",L"Com B1",L"Com B2"},st->curveBus+1,774,122,166,150);
 eqLabel(h,st,L"Pré-amplificação",32,585,175,26,true);HWND pre=eqControl(h,st,TRACKBAR_CLASSW,L"",TBS_NOTICKS|WS_TABSTOP,2800,212,582,370,30);SendMessageW(pre,TBM_SETRANGE,TRUE,MAKELONG(-240,240));SendMessageW(pre,TBM_SETPOS,TRUE,lround(s.preamp*10));eqEdit(h,st,2200,eqNumber(s.preamp),605,583,85);eqLabel(h,st,L"dB",698,587,40);if(st->tab==0)eqControl(h,st,L"BUTTON",L"Zerar bandas",BS_PUSHBUTTON|WS_TABSTOP,2700,786,580,160,34);
 const wchar_t* hints[]={
  L"Suba a banda para realçar essa parte do som. Desça para suavizar.",
  L"Marque o filtro desejado e ative o EQ paramétrico no topo.",
  L"Arraste os botões para cima ou para baixo. Arraste as barras para os lados.",
  L"Arraste as barras para ajustar a voz, ou digite o valor ao lado."
 };
 eqControl(h,st,L"STATIC",L"",SS_LEFT,EqLimiterLabel,24,630,795,20);
 HWND status=eqLabel(h,st,L"Os ajustes são aplicados ao áudio na hora.",24,650,680,26);
 SetWindowLongPtrW(status,GWLP_ID,2600);
 st->ids[st->count-1]=2600;
 eqLabel(h,st,hints[st->tab],24,680,680,22);
#ifndef EQ_BY_APP
 eqControl(h,st,L"BUTTON",L"Fechar",BS_PUSHBUTTON|WS_TABSTOP,EQ_CLOSE,716,659,112,40);
#endif
 eqControl(h,st,L"BUTTON",L"Concluir",BS_DEFPUSHBUTTON|WS_TABSTOP,EQ_APPLY,842,659,112,40,true);
 st->syncing=false;eqFilterFields(h);eqShowPage(h,st);
}
bool eqApply(HWND h,EqEditorState* st){
 // Concluir only validates the text; accepted edits already reached the engine.
 if(!eqValidatePage(h,st))return false;
 eqSetStatus(h,L"Ajustes em tempo real. As alterações já estão aplicadas.",false);return true;
}
void eqVoicePreset(HWND h,EqEditorState* st){
 int preset=int(SendDlgItemMessageW(h,3100,CB_GETCURSEL,0,0));if(preset<1||preset>4||editIndex>=3)return;
 if(fileBusy){eqSetStatus(h,L"Aguarde o WAV terminar de carregar.");return;}
 auto& live=strip(editIndex);live.mic=MicDefaults;live.compressor=1;live.gate=-80;live.ceiling=-1;
 if(preset<4){live.mic[NoiseReduction]=preset==1?6.f:(preset==2?18.f:12.f);live.mic[NoiseFloor]=preset==2?-48.f:-55.f;live.mic[Highpass]=preset==1?75.f:90.f;live.mic[Lowpass]=preset==1?16000.f:14000.f;live.mic[CompThreshold]=preset==3?-24.f:-20.f;live.mic[DeessAmount]=preset==3?6.f:3.f;live.compressor=preset==3?3.5f:2.2f;live.gate=preset==2?-48.f:-55.f;if(preset==3){live.mic[CompMakeup]=3;live.mic[Saturation]=10;}}
 // Preserve every source EQ, preamp, fader, routing and monitor setting.
 st->draft.mic=live.mic;st->draft.compressor=live.compressor;st->draft.gate=live.gate;st->draft.ceiling=live.ceiling;
 st->syncing=true;for(int k=0;k<MicParamCount;k++){eqSetText(h,3000+k,eqNumber(live.mic[k]));eqSyncAdjuster(h,st,3000+k);}st->syncing=false;
 presets[editIndex]=5;customPresetNames[editIndex].clear();push();eqSetStatus(h,L"Preset de voz aplicado em tempo real somente neste microfone.",false);InvalidateRect(h,nullptr,FALSE);
}
LRESULT CALLBACK editorProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){auto* st=(EqEditorState*)GetWindowLongPtrW(h,GWLP_USERDATA);switch(msg){
 case WM_CREATE:{INITCOMMONCONTROLSEX ic{sizeof(ic),ICC_BAR_CLASSES};InitCommonControlsEx(&ic);st=new EqEditorState;SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)st);st->draft=strip(editIndex);if(editIndex<Sources){st->color=channelColors[editIndex];st->name=names[editIndex];}st->background=CreateSolidBrush(RGB(29,48,63));st->editBackground=CreateSolidBrush(RGB(50,74,93));st->panelBackground=CreateSolidBrush(RGB(43,65,82));st->font=CreateFontW(-15,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");st->bold=CreateFontW(-18,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");eqBuild(h,st);SetTimer(h,1,120,nullptr);return 0;}
 case WM_ERASEBKGND:return 1;
 case WM_DRAWITEM:if(st){eqDrawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(lp),st);return TRUE;}break;
 case WM_NOTIFY:if(st){auto* draw=reinterpret_cast<NMCUSTOMDRAW*>(lp);if(draw->hdr.code==NM_CUSTOMDRAW&&((draw->hdr.idFrom>=1100&&draw->hdr.idFrom<1110)||draw->hdr.idFrom==2800||draw->hdr.idFrom>=EqSliderOffset)){
  if(const auto* adjuster=eqAdjuster(st,int(draw->hdr.idFrom)-EqSliderOffset);adjuster&&adjuster->rotary){
   if(draw->dwDrawStage!=CDDS_PREPAINT)return CDRF_SKIPDEFAULT;
   RECT bounds{};GetClientRect(draw->hdr.hwndFrom,&bounds);
   FillRect(draw->hdc,&bounds,st->panelBackground);
   const int x=(bounds.right+bounds.left)/2,y=(bounds.bottom+bounds.top)/2;
   const double angle=(135.+270.*SendMessageW(draw->hdr.hwndFrom,TBM_GETPOS,0,0)/1000.)*0.01745329252;
   HBRUSH face=CreateSolidBrush(RGB(29,48,63));HPEN edge=CreatePen(PS_SOLID,1,RGB(106,145,163));
   auto oldBrush=SelectObject(draw->hdc,face);auto oldPen=SelectObject(draw->hdc,edge);
   Ellipse(draw->hdc,x-15,y-15,x+16,y+16);
   HPEN indicator=CreatePen(PS_SOLID,2,RGB(125,248,181));SelectObject(draw->hdc,indicator);
   MoveToEx(draw->hdc,x+int(5*cos(angle)),y+int(5*sin(angle)),nullptr);
   LineTo(draw->hdc,x+int(12*cos(angle)),y+int(12*sin(angle)));
   SelectObject(draw->hdc,oldPen);SelectObject(draw->hdc,oldBrush);
   DeleteObject(indicator);DeleteObject(edge);DeleteObject(face);
   if(GetFocus()==draw->hdr.hwndFrom)DrawFocusRect(draw->hdc,&bounds);
   return CDRF_SKIPDEFAULT;
  }
  if(draw->dwDrawStage==CDDS_PREPAINT){FillRect(draw->hdc,&draw->rc,st->panelBackground);return CDRF_NOTIFYITEMDRAW;}
  if(draw->dwDrawStage==CDDS_ITEMPREPAINT){RECT r=draw->rc;bool vertical=draw->hdr.idFrom>=1100&&draw->hdr.idFrom<1110;
   if(draw->dwItemSpec==TBCD_CHANNEL){RECT thumb{};SendMessageW(draw->hdr.hwndFrom,TBM_GETTHUMBRECT,0,(LPARAM)&thumb);GetClientRect(draw->hdr.hwndFrom,&r);if(vertical){int cx=(thumb.left+thumb.right)/2;r={cx-2,8,cx+2,r.bottom-8};}else{int cy=(thumb.top+thumb.bottom)/2;r={8,cy-2,r.right-8,cy+2};}HBRUSH rail=CreateSolidBrush(RGB(26,49,65));FillRect(draw->hdc,&r,rail);DeleteObject(rail);if(vertical)r.top=(thumb.top+thumb.bottom)/2;else r.right=(thumb.left+thumb.right)/2;HBRUSH fill=CreateSolidBrush(RGB(125,248,181));FillRect(draw->hdc,&r,fill);DeleteObject(fill);return CDRF_SKIPDEFAULT;}
   if(draw->dwItemSpec==TBCD_THUMB){SendMessageW(draw->hdr.hwndFrom,TBM_GETTHUMBRECT,0,(LPARAM)&r);int cx=(r.left+r.right)/2,cy=(r.top+r.bottom)/2;HBRUSH fill=CreateSolidBrush(RGB(125,248,181));HPEN edge=CreatePen(PS_SOLID,1,RGB(213,255,231));auto ob=SelectObject(draw->hdc,fill);auto op=SelectObject(draw->hdc,edge);Ellipse(draw->hdc,cx-7,cy-7,cx+8,cy+8);SelectObject(draw->hdc,op);SelectObject(draw->hdc,ob);DeleteObject(edge);DeleteObject(fill);if(GetFocus()==draw->hdr.hwndFrom)DrawFocusRect(draw->hdc,&r);return CDRF_SKIPDEFAULT;}
  }
 }}break;
 case WM_CTLCOLORSTATIC:case WM_CTLCOLORBTN:case WM_CTLCOLORLISTBOX:case WM_CTLCOLOREDIT:if(st){HDC dc=(HDC)wp;SetTextColor(dc,RGB(226,235,242));if(msg==WM_CTLCOLOREDIT||msg==WM_CTLCOLORLISTBOX){SetBkColor(dc,RGB(50,74,93));return (LRESULT)st->editBackground;}RECT area{};GetWindowRect((HWND)lp,&area);MapWindowPoints(nullptr,h,(POINT*)&area,2);bool inPanel=area.top>=112&&area.top<626;SetBkMode(dc,TRANSPARENT);SetBkColor(dc,inPanel?RGB(43,65,82):RGB(29,48,63));return (LRESULT)(inPanel?st->panelBackground:st->background);}break;
 case WM_COMMAND:if(!st||st->syncing)break;{int id=LOWORD(wp),code=HIWORD(wp);if(id>=2100&&id<=2103){if(id==2103&&editIndex>=3)return 0;if(!eqValidatePage(h,st))return 0;st->tab=id-2100;eqBuild(h,st);return 0;}if(id==3100&&code==CBN_SELCHANGE){eqVoicePreset(h,st);return 0;}if(id==EQ_APPLY){if(eqApply(h,st))DestroyWindow(h);return 0;}if(id==EQ_CLOSE){DestroyWindow(h);return 0;}if(id==2700){st->syncing=true;st->draft.eq.fill(0);for(int i=0;i<10;i++){eqSetText(h,1000+i,L"0");SendDlgItemMessageW(h,1100+i,TBM_SETPOS,TRUE,0);}st->syncing=false;eqLiveChange(h,st,2700);for(int i=0;i<10;i++)InvalidateRect(GetDlgItem(h,1100+i),nullptr,FALSE);InvalidateRect(h,nullptr,FALSE);return 0;}if(id==2500&&code==CBN_SELCHANGE){int n=(int)SendDlgItemMessageW(h,2500,CB_GETCURSEL,0,0);st->curveBus=n<=0?-1:n-1;InvalidateRect(h,nullptr,FALSE);return 0;}if(id==2200&&code==EN_CHANGE){double v;if(eqRead(h,2200,-24,24,v)){st->draft.preamp=(float)v;SendDlgItemMessageW(h,2800,TBM_SETPOS,TRUE,lround(v*10));InvalidateRect(GetDlgItem(h,2800),nullptr,FALSE);InvalidateRect(h,nullptr,FALSE);}eqLiveChange(h,st,id);return 0;}if(id>=1000&&id<1010&&code==EN_CHANGE){eqUpdateBand(h,st,id-1000);eqLiveChange(h,st,id);return 0;}if(code==EN_CHANGE||code==BN_CLICKED||code==CBN_SELCHANGE){if(code==EN_CHANGE)eqSyncAdjuster(h,st,id);if(code==CBN_SELCHANGE&&id>=1600&&id<1606)eqFilterFields(h);eqLiveChange(h,st,id);InvalidateRect(h,nullptr,FALSE);}}break;
 case WM_HSCROLL:case WM_VSCROLL:if(st){HWND slider=(HWND)lp;int id=slider?GetDlgCtrlID(slider):(int)LOWORD(wp);if(const auto* adjuster=eqAdjuster(st,id-EqSliderOffset)){
  const auto value=adjuster->value(int(SendMessageW(slider,TBM_GETPOS,0,0)));
  st->syncing=true;eqSetText(h,adjuster->field,eqNumber(value));st->syncing=false;
  eqLiveChange(h,st,adjuster->field);InvalidateRect(slider,nullptr,FALSE);InvalidateRect(h,nullptr,FALSE);return 0;
 }if(id==2800){float v=(float)SendDlgItemMessageW(h,id,TBM_GETPOS,0,0)/10;st->syncing=true;eqSetText(h,2200,num(v,1));st->syncing=false;st->draft.preamp=v;eqLiveChange(h,st,2200);InvalidateRect(slider,nullptr,FALSE);InvalidateRect(h,nullptr,FALSE);return 0;}if(id>=1100&&id<1110){int i=id-1100;double v=(double)SendDlgItemMessageW(h,id,TBM_GETPOS,0,0)/-10;st->syncing=true;eqSetText(h,1000+i,num((float)v,1));st->syncing=false;st->draft.eq[i]=(float)v;eqLiveChange(h,st,1000+i);InvalidateRect(slider,nullptr,FALSE);InvalidateRect(h,nullptr,FALSE);return 0;}}break;
 case WM_TIMER:if(st&&wp==1)eqUpdateLimiter(h,*st);return 0;
 case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(h,&ps);RECT r;GetClientRect(h,&r);if(st){FillRect(dc,&r,st->background);eqPaintGraph(h,dc,st);}EndPaint(h,&ps);return 0;}
 case WM_KEYDOWN:if(wp==VK_ESCAPE){DestroyWindow(h);return 0;}if(wp==VK_RETURN){if(eqApply(h,st))DestroyWindow(h);return 0;}break;
 case WM_DESTROY:if(st){if(st->font)DeleteObject(st->font);if(st->bold)DeleteObject(st->bold);if(st->background)DeleteObject(st->background);if(st->editBackground)DeleteObject(st->editBackground);if(st->panelBackground)DeleteObject(st->panelBackground);delete st;}SetWindowLongPtrW(h,GWLP_USERDATA,0);editor=nullptr;return 0;
 }return DefWindowProcW(h,msg,wp,lp);}
}
void openEditor(int i){if(editor){DestroyWindow(editor);editor=nullptr;}editIndex=std::clamp(i,0,Sources+Buses-1);INITCOMMONCONTROLSEX ic{sizeof(ic),ICC_BAR_CLASSES};InitCommonControlsEx(&ic);RECT r{0,0,980,720};DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN;AdjustWindowRectEx(&r,style,FALSE,WS_EX_TOOLWINDOW);MONITORINFO monitor{sizeof(monitor)};GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor);int px=monitor.rcWork.left+std::max(0L,(monitor.rcWork.right-monitor.rcWork.left-(r.right-r.left))/2),py=monitor.rcWork.top+std::max(0L,(monitor.rcWork.bottom-monitor.rcWork.top-(r.bottom-r.top))/2);std::wstring editorCaption=L"Equalizador — "+(editIndex<Sources?names[editIndex]:std::wstring(busName[editIndex-Sources]));editor=CreateWindowExW(WS_EX_TOOLWINDOW,L"EQEditor",editorCaption.c_str(),style,px,py,r.right-r.left,r.bottom-r.top,window,nullptr,instance,nullptr);if(editor){ShowWindow(editor,SW_SHOW);UpdateWindow(editor);}}
bool editorHandleMessage(MSG& message){
 if(!editor||(message.hwnd!=editor&&!IsChild(editor,message.hwnd)))return false;
 if(message.message==WM_KEYDOWN&&(message.wParam==VK_RETURN||message.wParam==VK_ESCAPE)){
  wchar_t kind[32]{};GetClassNameW(message.hwnd,kind,32);if(!_wcsicmp(kind,L"ComboBox")&&SendMessageW(message.hwnd,CB_GETDROPPEDSTATE,0,0))return false;
  SendMessageW(editor,WM_COMMAND,message.wParam==VK_RETURN?EQ_APPLY:EQ_CLOSE,0);return true;
 }
 return IsDialogMessageW(editor,&message)!=FALSE;
}



