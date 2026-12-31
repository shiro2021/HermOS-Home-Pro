// cgz IN OUT AVG_BITS : gzip whose pieces depend only on their own content (cut by content, full flush)
#include <zlib.h>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <cstdint>
#include <thread>
#include <atomic>
using namespace std;
int main(int c,char**v){ FILE*f=fopen(v[1],"rb"); fseek(f,0,SEEK_END); size_t n=ftell(f); rewind(f); vector<uint8_t> d(n); if(fread(d.data(),1,n,f)!=n) return 1; fclose(f);
 int bits=atoi(v[3]); uint64_t g[256],x=88172645463325252ull; for(auto&e:g){x^=x<<13;x^=x>>7;x^=x<<17;e=x;}
 uint64_t mask=((1ull<<bits)-1)<<(64-bits); size_t mn=1u<<(bits-2),mx=1u<<(bits+2);
 vector<size_t> cut{0}; uint64_t h=0; size_t s=0; for(size_t i=0;i<n;i++){h=(h<<1)+g[d[i]]; size_t l=i+1-s; if((l>=mn&&!(h&mask))||l>=mx){cut.push_back(i+1);s=i+1;h=0;}} if(cut.back()!=n)cut.push_back(n);
 size_t k=cut.size()-1; vector<vector<uint8_t>> o(k); atomic<size_t> nx{0}; vector<thread> t; for(int j=0;j<8;j++)t.emplace_back([&]{ z_stream z{}; deflateInit2(&z,9,8,-15,9,0); for(size_t i;(i=nx++)<k;){ deflateReset(&z); o[i].resize(deflateBound(&z,cut[i+1]-cut[i])+64); z.next_in=&d[cut[i]];z.avail_in=cut[i+1]-cut[i];z.next_out=o[i].data();z.avail_out=o[i].size(); deflate(&z,i+1==k?Z_FINISH:Z_FULL_FLUSH); o[i].resize(o[i].size()-z.avail_out);} }); for(auto&e:t)e.join();
 f=fopen(v[2],"wb"); uint8_t hd[10]={31,139,8,0,0,0,0,0,2,3}; fwrite(hd,1,10,f); for(auto&e:o)fwrite(e.data(),1,e.size(),f); uLong cr=crc32_z(0,d.data(),n); uint32_t e[2]={uint32_t(cr),uint32_t(n)}; fwrite(e,4,2,f); fclose(f); 
 if(c>4){ f=fopen(v[4],"w"); size_t p=10; for(auto&e:o){ fprintf(f,"%zu %zu %08lx%08lx\n",p,e.size(),crc32_z(0,e.data(),e.size()),adler32_z(1,e.data(),e.size())); p+=e.size(); } fclose(f);} printf("%zu pieces\n",k); }
