#include "steady.h"   /* -I of dde_bsd/src/driver/audio after tools/genode/audio-steady.patch */
#include <cstdio>
#include <cmath>
#include <vector>
#include <random>
#include <algorithm>
int main(){ std::mt19937 r(1); int bad=0; for(int kind=0;kind<5;kind++) for(double ppm: {0.,80.,-80.,16000.,-16000.}) {
 double const P=10000*(1+ppm*1e-6); int N=60000; std::vector<double> c(N); for(int i=0;i<N;i++) c[i]=4.29e9+i*P; auto b=c;
 for(int i=0;i+1<N;i++){ if(kind==1) c[i]+=r()%2000; if(kind==2&&r()%10==0) c[i]=b[i+1]-50; if(kind==3) c[i]=b[std::min(N-1,i|1)]+(i&1)*50; if(kind==4&&i%500<4&&i>9) c[i]=b[std::min(N-1,i-i%500+4)]-50; }
 std::sort(c.begin(),c.end()); Tone::Steady s(10000); unsigned prev=0; int anew=0; double mn=1e9,mx=0,amn=1e9,amx=-1e9; bool gap=false;
 for(int i=0;i<N;i++){ unsigned now=(unsigned)(unsigned long long)c[i]; auto x=s.next(now); if(i&&x.start!=prev&&!x.anew) gap=true; prev=x.end; anew+=x.anew; if(i>3000){ double d=x.end-x.start; mn=std::min(mn,d); mx=std::max(mx,d); double e=(int)(now-x.end); amn=std::min(amn,e); amx=std::max(amx,e);} }
 bool ok=!gap&&!anew&&mx-mn<=(kind==2||kind==4?16:12); bad+=!ok; printf("%s kind %d, quartz %+3.0f ppm: block %.0f..%.0f us, ends %.1f..%.1f ms before now, %d times anew\n",ok?"PASS":"FAIL",kind,ppm,mn,mx,amn/1000,amx/1000,anew); }
 return bad; }
