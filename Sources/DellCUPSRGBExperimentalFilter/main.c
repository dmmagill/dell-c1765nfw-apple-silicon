/*
 * SPDX-License-Identifier: MIT
 *
 * Uninstalled, review-only ARM64 RGB CUPS filter.  This is a literal native
 * implementation of the *validated* RGB status&3==1 converter and captured
 * Normal-screen replay only.  It has no network code and emits nothing until
 * the whole CUPS Raster has passed its fixed-profile checks.
 */
#include <cups/cups.h>
#include <cups/raster.h>
#include <CommonCrypto/CommonDigest.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../DellCUPSGrayExperimentalFilter/native_t82.h"

enum { OUT_W=10240, OUT_BPL=1280, LINE=5120, LUT6_BYTES=0x4cc4,
       SCREEN_DATA_BYTES=2448, MAX_DOCUMENT_BYTES=512*1024*1024 };
static const char *kDefaultResources = "/Library/Application Support/Dell C1765 Experimental";
static const unsigned screen_w[4]={96,96,108,108};
static const unsigned screen_h[4]={6,6,6,6};
static const unsigned screen_step[4]={252,228,261,279};
static const unsigned payload_for_lane[4]={2,1,0,3};
static const unsigned strides[3]={1156,68,4};
static const unsigned char masks[8]={0x80,0x40,0x20,0x10,0x08,0x04,0x02,0x01};

static void fail(const char *m) { fprintf(stderr,"ERROR: RGB experimental filter: %s\n",m); }
static int write_all(int fd,const unsigned char *p,size_t n) { while(n) { ssize_t r=write(fd,p,n); if(r<0&&errno==EINTR)continue; if(r<=0)return 0; p+=(size_t)r;n-=(size_t)r; } return 1; }
static int read_all(int fd,unsigned char *p,size_t n) { while(n) { ssize_t r=read(fd,p,n); if(r<0&&errno==EINTR)continue; if(r<=0)return 0; p+=(size_t)r;n-=(size_t)r; } return 1; }
static char *next_option_word(char **cursor) {
    char *read = *cursor;
    while (*read == ' ') read++;
    if (!*read) { *cursor = read; return NULL; }
    char *word = read, *write = read;
    while (*read && *read != ' ') {
        if (*read == '\\' && read[1]) read++;
        *write++ = *read++;
    }
    if (*read == ' ') read++;
    *write = '\0';
    *cursor = read;
    return word;
}
static void put24(unsigned char *p,size_t n){p[0]=n;p[1]=n>>8;p[2]=n>>16;}
static void put32(unsigned char *p,size_t n){p[0]=n;p[1]=n>>8;p[2]=n>>16;p[3]=n>>24;}

static int read_exact_file(const char *path, unsigned char *out, size_t expected) {
    struct stat st; int fd=open(path,O_RDONLY); if(fd<0)return 0;
    int ok=!fstat(fd,&st)&&st.st_size==(off_t)expected&&read_all(fd,out,expected); close(fd); return ok;
}
static int sha256_matches(const unsigned char *data,size_t length,const char *expected){
    static const char digits[]="0123456789abcdef";unsigned char digest[CC_SHA256_DIGEST_LENGTH];char actual[CC_SHA256_DIGEST_LENGTH*2+1];
    if(!CC_SHA256(data,(CC_LONG)length,digest))return 0;
    for(size_t i=0;i<sizeof(digest);i++){actual[2*i]=digits[digest[i]>>4];actual[2*i+1]=digits[digest[i]&15];}actual[sizeof(actual)-1]=0;
    return !strcmp(actual,expected);
}
static int options_ok(const char *s, char *reason, size_t reason_size, unsigned *page_code) {
    /* CUPS omits one-choice PPD defaults from argv[5]. This PPD exposes only
       Standard, Auto, toner-save off, 600dpi, and Plain. Absence means those
       defaults; an explicit conflicting value is still rejected. */
    if(!s){snprintf(reason,reason_size,"options-null");return 0;}
    char *copy=strdup(s),*cursor=NULL; unsigned seen=0,media_page=0; int ok=1;
    if(!copy){snprintf(reason,reason_size,"options-allocation");return 0;}
    *page_code=0;
    cursor=copy;
    for(char *w=next_option_word(&cursor);w;w=next_option_word(&cursor)){
        if(!strcmp(w,"noTonerMode")){if(seen&16){snprintf(reason,reason_size,"noTonerMode-duplicate");ok=0;break;}seen|=16;continue;}
        if(!strcmp(w,"finishings=3")||!strcmp(w,"number-up=1")||!strcmp(w,"nocollate")||
           !strcmp(w,"Duplex=None")||!strcmp(w,"sides=one-sided")||!strcmp(w,"AP_ColorMatchingMode=AP_VendorColorMatching")||
           !strcmp(w,"AP_D_InputSlot=")||!strcmp(w,"PaperInfoIsSuggested..b.")||
           !strcmp(w,"pserrorhandler-requested=standard"))continue;
        if(!strncmp(w,"com.apple.print.",16)||!strncmp(w,"job-",4)||!strncmp(w,"time-",5)||!strncmp(w,"date-",5))continue;
        char *eq=strchr(w,'='); if(!eq){snprintf(reason,reason_size,"token-without-value");ok=0;break;} *eq=0; const char *v=eq+1; unsigned bit=0;
        if(!strcmp(w,"ColorModel")&&!strcmp(v,"RGB"))bit=1;
        else if(!strcmp(w,"PageSize")&&(!strcmp(v,"A4")||!strcmp(v,"Letter"))){bit=2;*page_code=!strcmp(v,"A4")?1:4;}
        else if(!strcmp(w,"Resolution")||!strcmp(w,"DrvResolution")||!strcmp(w,"PrinterResolution")){
            if(strcmp(v,"600dpi")){snprintf(reason,reason_size,"%s-value",w);ok=0;break;}
            continue;
        }
        else if(!strcmp(w,"ImageType")&&!strcmp(v,"Standard"))bit=8;
        else if(!strcmp(w,"Screen")&&!strcmp(v,"Auto"))bit=32;
        else if(!strcmp(w,"TonerMode")&&(!strcmp(v,"False")||!strcmp(v,"false")))bit=16;
        else if(!strcmp(w,"MediaType")){
            if(strcmp(v,"Plain")){snprintf(reason,reason_size,"%s-value",w);ok=0;break;}
            continue;
        }
        else if(!strcmp(w,"media")){
            if(!strcmp(v,"A4"))media_page=1;
            else if(!strcmp(v,"Letter"))media_page=4;
            else {snprintf(reason,reason_size,"%s-value",w);ok=0;break;}
            continue;
        }
        else if(!strcmp(w,"DestinationPrinterID")){
            if(!*v){snprintf(reason,reason_size,"%s-value",w);ok=0;break;}
            for(const unsigned char *p=(const unsigned char *)v;*p;p++)
                if(!((*p>='A'&&*p<='Z')||(*p>='a'&&*p<='z')||(*p>='0'&&*p<='9')||*p=='_'||*p=='-'||*p=='.')){snprintf(reason,reason_size,"%s-value",w);ok=0;break;}
            if(!ok)break;
            continue;
        }
        else if(!strncmp(w,"job-",4)||!strncmp(w,"time-",5)||!strncmp(w,"date-",5)||
                !strcmp(w,"document-name-supplied")||!strncmp(w,"com.apple.print.",16))continue;
        else {snprintf(reason,reason_size,"%s-value",w);ok=0;break;}
        if(seen&bit){snprintf(reason,reason_size,"%s-duplicate",w);ok=0;break;} seen|=bit;
    }
    if(ok&&media_page&&*page_code&&media_page!=*page_code){snprintf(reason,reason_size,"media-PageSize-mismatch");ok=0;}
    unsigned missing=(~seen)&(1|2);
    if(ok&&missing){snprintf(reason,reason_size,"required-mask-0x%02x",missing);ok=0;}
    free(copy); return ok;
}
static void convert(const unsigned char lut[LUT6_BYTES],const unsigned char rgb[3],unsigned char o[4]) {
    if(rgb[0]==255&&rgb[1]==255&&rgb[2]==255){memset(o,0,4);return;}
    if(!rgb[0]&&!rgb[1]&&!rgb[2]){memcpy(o,lut+LUT6_BYTES-4,4);return;}
    unsigned base[3],frac[3],order[3]={0,1,2};
    for(unsigned a=0;a<3;a++){base[a]=(15-(rgb[a]>>4))*strides[a];frac[a]=(rgb[a]&15)+1;}
    for(unsigned a=0;a<3;a++)for(unsigned b=a+1;b<3;b++)if(frac[order[b]]<frac[order[a]] || (frac[order[b]]==frac[order[a]]&&order[b]<order[a])){unsigned t=order[a];order[a]=order[b];order[b]=t;}
    unsigned v0=frac[order[0]],v1=frac[order[1]],v2=frac[order[2]], weight[4]={8*v0,8*(v1-v0),8*(v2-v1),8*(16-v2)};
    unsigned node[4]; node[0]=base[0]+base[1]+base[2];node[1]=node[0]+strides[order[0]];node[2]=node[1]+strides[order[1]];node[3]=node[2]+strides[order[2]];
    for(unsigned q=0;q<4;q++){unsigned total=0;for(unsigned k=0;k<4;k++)total+=weight[k]*lut[node[k]+q];o[q]=(unsigned char)(total>>7);}
}
static unsigned char screen(unsigned char v,const unsigned char *t,unsigned a,unsigned b){return v<t[0]?0:v>=t[2]?(unsigned char)(a+b):v>=t[1]?(unsigned char)a:(unsigned char)b;}
static int make_planes(cups_raster_t *r,const unsigned char lut[LUT6_BYTES],const unsigned char tables[4][648],unsigned width,unsigned height,unsigned bpl,unsigned char *planes[4]) {
    if(!r)return 0;
    unsigned char *row=malloc(bpl),lanes[4][LINE];int ok=row!=NULL;
    for(unsigned y=0;ok&&y<height;y++){
        if(cupsRasterReadPixels(r,row,bpl)!=bpl){ok=0;break;}
        /* DEFRGB2CMYK produces four adjacent numeric lanes; transpose them
           into the four Buffer2LineCMYK slices before the captured screen loop. */
        for(unsigned x=0;x<LINE;x++){unsigned char rgb[3]={255,255,255},v[4];if(x<width)memcpy(rgb,row+3*x,3);convert(lut,rgb,v);for(unsigned q=0;q<4;q++)lanes[q][x]=v[q];}
        for(unsigned q=0;q<4;q++){unsigned char *dst=planes[payload_for_lane[q]]+(size_t)y*OUT_BPL;memset(dst,0,OUT_BPL);unsigned rw=screen_w[q],rh=screen_h[q],base=((y/rh)*screen_step[q])%rw;const unsigned char *table=tables[q]+(y%rh)*rw;for(unsigned x=0;x<LINE;x++){unsigned at=(base+3*x)%rw,pair=2*(x&3);dst[x>>2]=(unsigned char)(dst[x>>2]+screen(lanes[q][x],table+at,masks[pair],masks[pair+1]));}}
    }
    free(row);return ok;
}
static int emit_job_start(int fd,unsigned page_code,const char *user,const char *title){
    /* Envelope policy audited against the retained original A4 and Letter
       streams: JP literal; PS page/device fields derived below; PS+23 and
       PS+41..63 fixed zero in the tested profile; PE+6..63 is explicitly
       zeroed, except PE+9=01. This is empirical A4/Letter RGB
       Standard/Auto/TonerMode=False policy, not recovered PE semantics.
       No captured stream or payload is read. */
    (void)page_code;
    char host[256]={0},pjl[1024]; if(gethostname(host,sizeof(host)-1)) strcpy(host,"offline");
    /* Metadata is untrusted job input. Replace control characters and quotes
       before placing it in quoted PJL attributes. */
    char safe_host[256],safe_user[128],safe_title[256];
    const char *src[3]={host,user,title}; char *dst[3]={safe_host,safe_user,safe_title}; size_t cap[3]={sizeof(safe_host),sizeof(safe_user),sizeof(safe_title)};
    for(unsigned k=0;k<3;k++){size_t j=0;const unsigned char *p=(const unsigned char *)(src[k]?src[k]:"");for(;*p&&j+1<cap[k];p++)dst[k][j++]=(*p>=0x20&&*p<0x7f&&*p!='"'&&*p!='\\')?(char)*p:'_';dst[k][j]=0;}
    int pn=snprintf(pjl,sizeof(pjl),"\033%%-12345X@PJL JOB NAME=PRINTER\r\n@PJL SET JOBATTR=\"HOST:%s\"\r\n@PJL SET JOBATTR=\"USER:%s\"\r\n@PJL SET JOBATTR=\"DOCU:%s\"\r\n@PJL SET JOBATTR=\"OWNR:%s\"\r\n@PJL SET DUPLEX=OFF\r\n@PJL SET MEDIASOURCE=0\r\n@PJL SET RENDERMODE=COLOR\r\n@PJL SET RESOLUTION=600\r\n@PJL SET BITSPERPIXEL=2\r\n@PJL SET COPIES=1\r\n@PJL SET JOBATTR=\"MMSI:OFF\"\r\n@PJL ENTER LANGUAGE=HBPL\r\n",safe_host,safe_user,safe_title,safe_user);
    /* Four 2-bit samples per byte. Use the stock 2-bit job header with
       barcode and image enhancement disabled (JP offsets 8 and 9). */
    unsigned char jp[64]={0}; memcpy(jp,"\033JP\004\001\000\000\001",8);
    return pn>=0&&(size_t)pn<sizeof(pjl)&&write_all(fd,(const unsigned char *)pjl,(size_t)pn)&&write_all(fd,jp,sizeof(jp));
}
static int emit_page(int fd,unsigned char *planes[4],unsigned height,unsigned page_code){
    unsigned char *streams[4]={0},ps[64]={0},pe[64]={0};size_t sl[4]={0};int ok=0;
    memcpy(ps,"\033PS<",4);put32(ps+4,5120);put32(ps+8,height);put32(ps+12,(size_t)height*5120);ps[20]=(unsigned char)page_code;ps[21]=1;ps[22]=1;ps[24]=0x58;ps[25]=0x02;
    for(unsigned p=0;p<4;p++)if(!dell_t82_encode_10240(planes[p],(size_t)OUT_BPL*height,OUT_W,height,&streams[p],&sl[p])||sl[p]>0xffffff)goto done;
    size_t total=sl[0]+sl[1]+sl[2]+sl[3];off_t start=lseek(fd,0,SEEK_CUR);if(start<0||(uint64_t)start+128u+total>MAX_DOCUMENT_BYTES)goto done;put32(ps+16,total);for(unsigned p=0;p<4;p++)put24(ps+26+4*p,sl[p]);memcpy(pe,"\033PE<",4);pe[9]=1;
    ok=write_all(fd,ps,sizeof(ps));for(unsigned p=0;p<4;p++)ok=ok&&write_all(fd,streams[p],sl[p]);ok=ok&&write_all(fd,pe,sizeof(pe));
done:for(unsigned p=0;p<4;p++)free(streams[p]);return ok;
}
static int render_page(cups_raster_t *r,const unsigned char l[LUT6_BYTES],const unsigned char tables[4][648],const cups_page_header2_t *h,unsigned char *planes[4]){
    for(unsigned p=0;p<4;p++){planes[p]=calloc((size_t)OUT_BPL,h->cupsHeight);if(!planes[p])return 0;}
    return make_planes(r,l,tables,h->cupsWidth,h->cupsHeight,h->cupsBytesPerLine,planes);
}
static void free_planes(unsigned char *planes[4]){for(unsigned p=0;p<4;p++){free(planes[p]);planes[p]=NULL;}}
static int header_ok(const cups_page_header2_t *h,unsigned page_code){
    unsigned expected_width=page_code==1?4769:4911,expected_height=page_code==1?6828:6411,expected_bpl=expected_width*3;
    return h->cupsWidth==expected_width&&h->cupsHeight==expected_height&&h->cupsBytesPerLine==expected_bpl&&h->cupsBitsPerColor==8&&h->cupsBitsPerPixel==24&&h->cupsNumColors==3&&h->HWResolution[0]==600&&h->HWResolution[1]==600;
}
static int spool_copy_to_stdout(int fd){unsigned char buf[65536];if(lseek(fd,0,SEEK_SET)<0)return 0;for(;;){ssize_t n=read(fd,buf,sizeof(buf));if(n<0&&errno==EINTR)continue;if(n<0)return 0;if(!n)return 1;if(!write_all(STDOUT_FILENO,buf,(size_t)n))return 0;}}
int main(int argc,char **argv){
    const char *resource_dir=getenv("DELL_C1765_EXPERIMENTAL_RGB_RESOURCE_DIR");
    char staged_resource_dir[1024];
    if(!resource_dir){
        resource_dir=kDefaultResources;
        char probe[1200];snprintf(probe,sizeof(probe),"%s/rgb-record6.bin",resource_dir);
        if(access(probe,R_OK)!=0){const char *serverbin=getenv("CUPS_SERVERBIN");if(serverbin&&serverbin[0]=='/'&&snprintf(staged_resource_dir,sizeof(staged_resource_dir),"%s/dell-c1765-support",serverbin)<(int)sizeof(staged_resource_dir))resource_dir=staged_resource_dir;}
    }
    if(argc!=6&&argc!=7){fail("unexpected CUPS filter argument count");return 1;}
    if(strcmp(argv[4],"1")){fail("only one copy is supported");return 1;}
    char option_reason[128]={0};unsigned page_code=0;
    if(!options_ok(argv[5],option_reason,sizeof(option_reason),&page_code)){char message[192];snprintf(message,sizeof(message),"fixed-profile options rejected (%s)",option_reason[0]?option_reason:"unknown");fail(message);return 1;}
    char lut_path[1024],screen_path[1024]; unsigned char l[LUT6_BYTES],screen_data[SCREEN_DATA_BYTES],tables[4][648]={{0}};
    if(resource_dir[0]!='/'||snprintf(lut_path,sizeof(lut_path),"%s/rgb-record6.bin",resource_dir)>=(int)sizeof(lut_path)||snprintf(screen_path,sizeof(screen_path),"%s/rgb-normal-screen-tables.bin",resource_dir)>=(int)sizeof(screen_path)||!read_exact_file(lut_path,l,sizeof(l))||!read_exact_file(screen_path,screen_data,sizeof(screen_data))||!sha256_matches(l,sizeof(l),"ca6d939d623afd1c8d9253f7f5efc9e76aff9ac7d2c081a2b7da0318d1a2bb02")||!sha256_matches(screen_data,sizeof(screen_data),"cbb6ae0a026af5ea7d45116de2d53318bdeeb3fa7f897b05d1c935208497e942")){fail("pinned RGB LUT/screen resources are missing, malformed, or modified");return 1;}
    memcpy(tables[0],screen_data,576);memcpy(tables[1],screen_data+576,576);memcpy(tables[2],screen_data+1152,648);memcpy(tables[3],screen_data+1800,648);
    const char *input=argc==7?argv[6]:NULL;int fd=input?open(input,O_RDONLY):dup(STDIN_FILENO);
    if(fd<0){fail("cannot open CUPS Raster input");return 1;}
    cups_raster_t *r=cupsRasterOpen(fd,CUPS_RASTER_READ);cups_page_header2_t h={0};
    if(!r){close(fd);fail("cannot open CUPS Raster");return 1;}
    char temp_name[1024]={0};int spool=cupsTempFd(temp_name,sizeof(temp_name));if(spool<0){cupsRasterClose(r);close(fd);fail("cannot create CUPS temporary output");return 1;}
    unsigned page_count=0;int emitted_start=0,ok=1;
    const int trace_raster=getenv("DELL_TRACE_RASTER")!=NULL;
    for(;;){
        memset(&h,0,sizeof(h));
        if(!cupsRasterReadHeader2(r,&h)){if(trace_raster)fprintf(stderr,"TRACE RGB raster header EOF after %u pages: %s\n",page_count,cupsRasterErrorString()?cupsRasterErrorString():"(null)");if(cupsRasterErrorString()&&*cupsRasterErrorString())ok=0;break;}
        if(trace_raster)fprintf(stderr,"TRACE RGB page %u header %ux%u bpl=%u colors=%u bpp=%u\n",page_count+1,h.cupsWidth,h.cupsHeight,h.cupsBytesPerLine,h.cupsNumColors,h.cupsBitsPerPixel);
        if(++page_count>100||!header_ok(&h,page_code)){fail("CUPS Raster page is outside the selected fixed RGB profile");ok=0;break;}
        if(!emitted_start){if(!emit_job_start(spool,page_code,argv[2],argv[3])){ok=0;break;}emitted_start=1;}
        unsigned char *planes[4]={0};
        if(!render_page(r,l,tables,&h,planes)){if(trace_raster)fprintf(stderr,"TRACE RGB pixel read failed on page %u\n",page_count);free_planes(planes);fail("CUPS Raster pixel read or fixed RGB replay failed");ok=0;break;}
        if(!emit_page(spool,planes,h.cupsHeight,page_code)){free_planes(planes);fail("review HBPL page assembly failed");ok=0;break;}
        free_planes(planes);
    }
    if(!page_count){fail("CUPS Raster contains no pages");ok=0;}
    if(ok&&!write_all(spool,(const unsigned char *)"\033%-12345X@PJL EOJ\r\n",19)){fail("cannot finalize HBPL job");ok=0;}
    if(ok&&!spool_copy_to_stdout(spool)){fail("cannot copy completed HBPL job");ok=0;}
    close(spool);if(temp_name[0])unlink(temp_name);cupsRasterClose(r);close(fd);return ok?0:1;
}

/* Keep this literal encoder shared with the already validated Gray target. */
#include "../DellCUPSGrayExperimentalFilter/native_t82.c"
