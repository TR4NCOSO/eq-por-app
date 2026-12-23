#ifdef EQ_BY_APP
constexpr int SpectrumBands=32;
constexpr float SpectrumFloor=-72.f;
int spectrumBus=0;
std::array<float,SpectrumBands> spectrumLevels;
void clearSpectrum(){spectrumLevels.fill(SpectrumFloor);}

void transformSpectrum(std::array<std::complex<float>,SpectrumSamples>& bins){
 for(unsigned i=1,j=0;i<bins.size();i++){
  unsigned bit=unsigned(bins.size()/2);
  while(j&bit){j^=bit;bit>>=1;}
  j^=bit;
  if(i<j)std::swap(bins[i],bins[j]);
 }
 for(size_t width=2;width<=bins.size();width*=2){
  const auto step=std::polar(1.f,-6.283185307f/float(width));
  for(size_t start=0;start<bins.size();start+=width){
   std::complex<float> factor{1,0};
   for(size_t offset=0;offset<width/2;offset++){
    const auto a=bins[start+offset],b=bins[start+offset+width/2]*factor;
    bins[start+offset]=a+b;
    bins[start+offset+width/2]=a-b;
    factor*=step;
   }
  }
 }
}

bool updateSpectrum(){
 SpectrumFrame frame;
 if(!audio.running()||!audio.readSpectrum(frame)||frame.bus!=spectrumBus)return false;
 static const auto hann= []{
  std::array<float,SpectrumSamples> weights{};
  for(int i=0;i<SpectrumSamples;i++)weights[i]=.5f-.5f*std::cos(6.283185307f*i/(SpectrumSamples-1));
  return weights;
 }();
 std::array<std::complex<float>,SpectrumSamples> left,right;
 for(int i=0;i<SpectrumSamples;i++){
  left[i]=frame.samples[i].l*hann[i];
  right[i]=frame.samples[i].r*hann[i];
 }
 transformSpectrum(left);transformSpectrum(right);
 static const auto binEdges=[]{
  std::array<int,SpectrumBands+1> result{};
  for(int band=0;band<=SpectrumBands;band++){
   const double hz=40.*std::pow(400.,double(band)/SpectrumBands);
   result[band]=int(hz*SpectrumSamples/Rate);
  }
  return result;
 }();
 for(int band=0;band<SpectrumBands;band++){
  float magnitude=0;
  for(int bin=binEdges[band];bin<std::max(binEdges[band]+1,binEdges[band+1]);bin++)
   magnitude=std::max({magnitude,std::norm(left[bin]),std::norm(right[bin])});
  const float amplitude=std::sqrt(magnitude)*4.f/SpectrumSamples;
  const float db=std::clamp(20.f*std::log10(std::max(amplitude,1e-7f)),SpectrumFloor,0.f);
  spectrumLevels[band]=std::max(db,spectrumLevels[band]-4.f);
 }
 return true;
}

void drawSpectrum(float x){
 rounded({x+8,273,1662,408},card,6);
 text(L"ESPECTRO DE ÁUDIO",{x+24,282,x+247,307},muted,title.Get());
 button(x+274,281,92,24,std::wstring(busName[spectrumBus]),37);
 const D2D1_RECT_F plot{x+61,313,1645,384};
 fill(plot,dark);
 for(int tick=0;tick<=2;tick++){
  const float y=plot.top+(plot.bottom-plot.top)*tick/2;
  fill({plot.left,y,plot.right,y+1},line);
  text(tick==0?L"0 dB":tick==1?L"−36":L"−72",{x+18,y-8,x+58,y+11},muted,fontSmall.Get());
 }
 const float width=(plot.right-plot.left)/SpectrumBands;
 if(audio.running())for(int band=0;band<SpectrumBands;band++){
  if(spectrumLevels[band]<=SpectrumFloor)continue;
  const float height=(plot.bottom-plot.top)*(spectrumLevels[band]-SpectrumFloor)/(-SpectrumFloor);
  const float left=plot.left+band*width+1;
  fill({left,plot.bottom-height,left+width-2,plot.bottom},mint);
 }
 text(L"40 Hz",{plot.left,388,plot.left+54,405},muted,fontSmall.Get());
 centered(L"200 Hz",{plot.left+61,386,plot.left+112,407},muted);
 centered(L"1 kHz",{plot.left+147,386,plot.left+201,407},muted);
 centered(L"5 kHz",{plot.left+235,386,plot.left+283,407},muted);
 text(L"16 kHz",{plot.right-45,388,plot.right+8,405},muted,fontSmall.Get());
}
#endif
