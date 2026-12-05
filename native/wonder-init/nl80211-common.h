/* SPDX-License-Identifier: GPL-2.0-only
 * Shared zero-libc nl80211 transport, attribute encoding, and Wonder wiphy/iface
 * verification for wonder-init and standalone probe builds.
 */
#ifndef HOUJI_NL80211_COMMON_H
#define HOUJI_NL80211_COMMON_H

#include "uapi-values.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long usize;
typedef long ssize;
_Static_assert(sizeof(usize) == 8, "64-bit target required");

#ifdef __aarch64__
enum { SC_WRITE=64, SC_CLOSE=57, SC_EXIT=93, SC_SOCKET=198, SC_BIND=200,
       SC_GETSOCKNAME=204, SC_SENDTO=206, SC_RECVFROM=207, SC_PPOLL=73,
       SC_CLOCK=113, SC_IOCTL=29, SC_NANOSLEEP=101 };
static long call(long n, long a, long b, long c, long d, long e, long f)
{
	register long x0 __asm__("x0")=a, x1 __asm__("x1")=b, x2 __asm__("x2")=c;
	register long x3 __asm__("x3")=d, x4 __asm__("x4")=e, x5 __asm__("x5")=f;
	register long x8 __asm__("x8")=n;
	__asm__ volatile("svc 0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3),
			 "r"(x4), "r"(x5), "r"(x8) : "memory", "cc");
	return x0;
}
#else
/* Host-only parser/argument checks use the same code with x86-64 syscalls. */
enum { SC_WRITE=1, SC_CLOSE=3, SC_EXIT=60, SC_SOCKET=41, SC_BIND=49,
       SC_GETSOCKNAME=51, SC_SENDTO=44, SC_RECVFROM=45, SC_PPOLL=271,
       SC_CLOCK=228, SC_IOCTL=16, SC_NANOSLEEP=35 };
static long call(long n, long a, long b, long c, long d, long e, long f)
{
	register long r10 __asm__("r10")=d, r8 __asm__("r8")=e, r9 __asm__("r9")=f;
	long ret;
	__asm__ volatile("syscall" : "=a"(ret) : "a"(n), "D"(a), "S"(b),
			 "d"(c), "r"(r10), "r"(r8), "r"(r9) : "rcx","r11","memory","cc");
	return ret;
}
#endif

void *memcpy(void *d, const void *s, usize n)
{ u8 *a=d; const u8 *b=s; while(n--) *a++=*b++; return d; }
void *memset(void *d, int v, usize n)
{ u8 *p=d; while(n--) *p++=(u8)v; return d; }
static usize len(const char *s) { usize n=0; while(s[n]) n++; return n; }
static int equal(const char *a,const char *b)
{ while(*a && *a==*b) { a++; b++; } return *a==*b; }
static void out(const char *s)
{
	usize n=len(s);
	while(n) { long r=call(SC_WRITE,1,(long)s,n,0,0,0); if(r<=0) break; s+=r; n-=r; }
}
static void number(long v)
{
	char b[24], *p=b+sizeof(b)-1;
	unsigned long x;
	*p=0; if(v<0) { out("-"); x=(unsigned long)(-(v+1))+1; } else x=v;
	do { *--p='0'+x%10; x/=10; } while(x);
	out(p);
}
static __attribute__((noreturn)) void leave(int code)
{ call(SC_EXIT,code,0,0,0,0,0); __builtin_unreachable(); }
static __attribute__((noreturn)) void fail(const char *s,long code)
{ out("ERROR "); out(s); out(" code="); number(code); out("\n"); leave(1); }
static u32 decimal(const char *s,u32 max)
{
	u32 n=0;
	if(!*s) fail("empty integer",-22);
	for(;*s;s++) {
		if(*s<'0'||*s>'9'||n>max/10||(n==max/10&&(u32)(*s-'0')>max%10))
			fail("invalid integer",-22);
		n=n*10+*s-'0';
	}
	return n;
}

#ifdef WONDER_PROBE_FULL
static unsigned hex(char c)
{
	if(c>='0'&&c<='9') return c-'0';
	if(c>='a'&&c<='f') return c-'a'+10;
	if(c>='A'&&c<='F') return c-'A'+10;
	fail("invalid MAC",-22);
}
static void mac(const char *s,u8 dst[6])
{
	int i,any=0;
	if(len(s)!=17) fail("MAC must contain six octets",-22);
	for(i=0;i<6;i++) {
		if(i&&s[i*3-1]!=':') fail("invalid MAC separator",-22);
		dst[i]=(hex(s[i*3])<<4)|hex(s[i*3+1]); any|=dst[i];
	}
	if(!any||(dst[0]&1)) fail("BSSID must be nonzero unicast",-22);
}
#endif

struct nh { u32 size; u16 type,flags; u32 seq,pid; };
struct gh { u8 cmd,version; u16 reserved; };
struct ah { u16 size,type; };
struct addr { u16 family,pad; u32 pid,groups; };
struct times { long sec,nsec; };
struct pollfd { int fd; short events,revents; };
_Static_assert(sizeof(struct nh)==16 && sizeof(struct addr)==12, "netlink ABI");

static u8 tx[2048] __attribute__((aligned(8))), rx[65536] __attribute__((aligned(8)));
static usize used;
static int sock=-1;
static u32 sequence,port;
static u16 family;
static u32 want_phy,want_if;
static int got_family,got_phy,got_if;
#ifdef WONDER_PROBE_FULL
static int show_channels;
#endif
static u32 observed_freq,observed_width;

static u16 rd16(const void *p) { u16 x; memcpy(&x,p,2); return x; }
static u32 rd32(const void *p) { u32 x; memcpy(&x,p,4); return x; }
static usize align4(usize n) { return (n+3)&~(usize)3; }
static int attr_valid(const u8 *p,usize left)
{
	if(left<4) return 0;
	u16 n=rd16(p);
	return n>=4 && n<=left && align4(n)<=left;
}
static int attr_stream(const u8 *p,usize n)
{
	while(n) { if(!attr_valid(p,n)) return 0; usize k=align4(rd16(p)); p+=k; n-=k; }
	return 1;
}
static const u8 *find(const u8 *p,usize n,u16 key,usize *size)
{
	const u8 *found=0;
	if(!attr_stream(p,n)) fail("malformed attributes",-74);
	while(n) {
		u16 k=rd16(p), type=rd16(p+2)&0x3fff;
		if(type==key) {
			if(found) fail("duplicate scalar attribute",-74);
			found=p+4; *size=k-4;
		}
		usize step=align4(k); p+=step; n-=step;
	}
	return found;
}
static int str_attr(const u8 *p,usize n,const char *expected)
{ return p && n==len(expected)+1 && p[n-1]==0 && equal((const char *)p,expected); }
static u32 get32(const u8 *p,usize n,u16 key)
{
	usize k=0; const u8 *v=find(p,n,key,&k);
	if(!v||k!=4) fail("missing u32 attribute",key);
	return rd32(v);
}
static void begin(u16 type,u8 cmd,int dump)
{
	memset(tx,0,sizeof(tx)); used=sizeof(struct nh)+sizeof(struct gh);
	struct nh *h=(void *)tx; struct gh *g=(void *)(tx+sizeof(*h));
	h->type=type; h->flags=1|4|(dump?0x300:0); h->seq=++sequence; h->pid=port;
	g->cmd=cmd; g->version=1;
}
static void attr(u16 type,const void *p,usize n)
{
	usize total=align4(n+4);
	if(n>65531||used+total>sizeof(tx)) fail("request too large",-90);
	struct ah h={n+4,type};
	memcpy(tx+used,&h,4); if(n) memcpy(tx+used+4,p,n);
	memset(tx+used+4+n,0,total-4-n); used+=total;
}
static void a32(u16 t,u32 v) { attr(t,&v,4); }
static void a16(u16 t,u16 v) { attr(t,&v,2); }
static void a8(u16 t,u8 v) { attr(t,&v,1); }
static long millis(void)
{
	struct times t; long r=call(SC_CLOCK,1,(long)&t,0,0,0,0);
	if(r<0) fail("clock_gettime",r);
	return t.sec*1000+t.nsec/1000000;
}
static int ack_parse(const u8 *p,usize n,u16 type,u32 seq,int *error)
{
	struct nh orig;
	if(n<36) return 0;
	memcpy(&orig,p+20,16);
	if(orig.seq!=seq||orig.type!=type) return 0;
	*error=(int)rd32(p+16);
	return *error<=0 && *error>=-4095;
}

#ifdef WONDER_PROBE_FULL
static void frequencies(const u8 *p,usize n)
{
	if(!attr_stream(p,n)) fail("bad bands",-74);
	while(n) {
		usize bn=rd16(p)-4,sz=0; const u8 *f=find(p+4,bn,NL80211_BAND_ATTR_FREQS,&sz);
		if(f) {
			if(!attr_stream(f,sz)) fail("bad frequency list",-74);
			while(sz) {
				usize fn=rd16(f)-4,k=0; const u8 *v=find(f+4,fn,NL80211_FREQUENCY_ATTR_FREQ,&k);
				if(v&&k==4) {
					out("  freq="); number(rd32(v));
					if(find(f+4,fn,NL80211_FREQUENCY_ATTR_DISABLED,&k)) out(" disabled");
					if(find(f+4,fn,NL80211_FREQUENCY_ATTR_NO_IR,&k)) out(" no_ir");
					if(find(f+4,fn,NL80211_FREQUENCY_ATTR_RADAR,&k)) out(" radar");
					out("\n");
				}
				usize step=align4(rd16(f)); f+=step; sz-=step;
			}
		}
		usize step=align4(rd16(p)); p+=step; n-=step;
	}
}
#endif

enum answer { NONE,FAMILY,LIST,PHY,IFACE,REG };
static void answer(enum answer mode,const u8 *p,usize n)
{
	usize sz=0; const u8 *v;
	if(mode==FAMILY) {
		v=find(p,n,CTRL_ATTR_FAMILY_NAME,&sz);
		if(!str_attr(v,sz,"nl80211")) fail("unexpected generic-netlink family",-74);
		v=find(p,n,CTRL_ATTR_FAMILY_ID,&sz);
		if(!v||sz!=2||rd16(v)<16) fail("invalid family ID",-74);
		family=rd16(v); got_family=1; return;
	}
	if(mode==LIST||mode==PHY) {
		u32 phy=get32(p,n,NL80211_ATTR_WIPHY);
		v=find(p,n,NL80211_ATTR_WIPHY_NAME,&sz);
		if(mode==PHY) {
			if(phy!=want_phy||!str_attr(v,sz,"wonder")) fail("target is not Wonder wiphy",-19);
			got_phy=1;
		}
#ifdef WONDER_PROBE_FULL
		if(mode==LIST||show_channels) {
			out("phy="); number(phy);
			if(v) {
				if(!sz||v[sz-1]||len((const char *)v)!=sz-1) fail("invalid wiphy name",-74);
				out(" name="); out((const char *)v);
			}
			out("\n");
		}
		if(show_channels) { v=find(p,n,NL80211_ATTR_WIPHY_BANDS,&sz); if(v) frequencies(v,sz); }
#endif
		return;
	}
	if(mode==IFACE) {
		if(get32(p,n,NL80211_ATTR_IFINDEX)!=want_if ||
		   get32(p,n,NL80211_ATTR_WIPHY)!=want_phy ||
		   get32(p,n,NL80211_ATTR_IFTYPE)!=NL80211_IFTYPE_MONITOR)
			fail("interface identity mismatch",-19);
		v=find(p,n,NL80211_ATTR_IFNAME,&sz);
		if(!str_attr(v,sz,"wonder0")) fail("expected wonder0",-19);
		got_if=1;
		v=find(p,n,NL80211_ATTR_WIPHY_FREQ,&sz);
		observed_freq=(v&&sz==4)?rd32(v):0;
		v=find(p,n,NL80211_ATTR_CHANNEL_WIDTH,&sz);
		observed_width=(v&&sz==4)?rd32(v):0xffffffff;
		out("software_freq=");number(observed_freq);out(" width=");number(observed_width);out("\n");
		return;
	}
#ifdef WONDER_PROBE_FULL
	if(mode==REG) {
		v=find(p,n,NL80211_ATTR_REG_ALPHA2,&sz);
		if(!v||sz<2||sz>3) fail("invalid regulatory reply",-74);
		char country[3]={(char)v[0],(char)v[1],0};
		out("reg_alpha2="); out(country); out("\n");
	}
#endif
}

static void request(enum answer mode,int dump)
{
	struct nh *sent=(void *)tx;
	struct addr kernel={16,0,0,0};
	u8 cmd=((struct gh *)(tx+16))->cmd;
	int ack=0,done=0,reply=0;
	sent->size=used;
	long r=call(SC_SENDTO,sock,(long)tx,used,0,(long)&kernel,sizeof(kernel));
	if(r!=(long)used) fail("sendto",r);
	long end=millis()+5000;
	while(!(dump?done:(ack&&(mode==NONE||reply)))) {
		long left=end-millis(); if(left<=0) fail("netlink ACK timeout",-110);
		struct times t={left/1000,(left%1000)*1000000};
		struct pollfd f={sock,1,0};
		r=call(SC_PPOLL,(long)&f,1,(long)&t,0,0,0);
		if(r==-4) continue;
		if(r<=0) fail("netlink poll",r?r:-110);
		if(f.revents&~1) fail("netlink poll error",f.revents);
		struct addr from={0}; u32 addrlen=sizeof(from);
		r=call(SC_RECVFROM,sock,(long)rx,sizeof(rx),0x20,(long)&from,(long)&addrlen);
		if(r==-4) continue;
		if(r<=0||(usize)r>sizeof(rx)||addrlen!=sizeof(from)||
		   from.family!=16||from.pid||from.groups) fail("invalid netlink sender/size",r);
		usize remain=r; const u8 *p=rx;
		while(remain) {
			if(remain<16) fail("short netlink header",-74);
			struct nh h; memcpy(&h,p,16);
			if(h.size<16||h.size>remain||align4(h.size)>remain) fail("bad netlink size",-74);
			if(h.seq==sequence) {
				if(h.flags&0x10) fail("interrupted netlink dump",-4);
				if(h.type==2) {
					int error=0;
					if(!ack_parse(p,h.size,sent->type,sequence,&error))
						fail("short/unrelated/invalid ACK",-74);
					if(error) fail("kernel ACK",error);
					ack=1;
				} else if(h.type==3) {
					if(!dump||h.size<20) fail("unexpected DONE",-74);
					int error=(int)rd32(p+16);
					if(error) fail("dump error",error);
					done=1;
				} else if(h.type==sent->type) {
					if(h.size<20) fail("short genl reply",-74);
					u8 rc=p[16];
					if((mode==FAMILY&&rc!=CTRL_CMD_NEWFAMILY)||
					   ((mode==LIST||mode==PHY)&&rc!=NL80211_CMD_NEW_WIPHY)||
					   (mode==IFACE&&rc!=NL80211_CMD_NEW_INTERFACE)||
					   (mode==REG&&rc!=NL80211_CMD_GET_REG))
						fail("unexpected reply command",rc);
					if(mode!=NONE) answer(mode,p+20,h.size-20);
					reply=1;
				} else if(h.type!=1) fail("unexpected netlink type",h.type);
			}
			usize step=align4(h.size); p+=step; remain-=step;
		}
	}
	out(dump?"done=0 seq=":"ack=0 seq="); number(sequence); out(" cmd="); number(cmd); out("\n");
}

static void connect_netlink(void)
{
	sock=call(SC_SOCKET,16,3|0x80000,16,0,0,0);
	if(sock<0) fail("netlink socket",sock);
	struct addr local={16,0,0,0}; u32 size=sizeof(local);
	long r=call(SC_BIND,sock,(long)&local,sizeof(local),0,0,0);
	if(r<0) fail("netlink bind",r);
	r=call(SC_GETSOCKNAME,sock,(long)&local,(long)&size,0,0,0);
	if(r<0||size!=sizeof(local)||!local.pid) fail("getsockname",r);
	port=local.pid;
	begin(16,CTRL_CMD_GETFAMILY,0); attr(CTRL_ATTR_FAMILY_NAME,"nl80211",8);
	request(FAMILY,0); if(!got_family) fail("family missing",-2);
}

static void verify_phy(void)
{
	begin(family,NL80211_CMD_GET_WIPHY,0); a32(NL80211_ATTR_WIPHY,want_phy);
	request(PHY,0); if(!got_phy) fail("wiphy missing",-19);
}

static void verify_interface(int up)
{
	begin(family,NL80211_CMD_GET_INTERFACE,0); a32(NL80211_ATTR_IFINDEX,want_if);
	request(IFACE,0); if(!got_if) fail("interface missing",-19);
	struct { char name[16]; u8 data[24]; } ifr={0};
	memcpy(ifr.name,"wonder0",8);
	long fd=call(SC_SOCKET,2,2|0x80000,0,0,0,0);
	if(fd<0) fail("ioctl socket",fd);
	long r=call(SC_IOCTL,fd,0x8913,(long)&ifr,0,0,0);
	call(SC_CLOSE,fd,0,0,0,0,0);
	if(r<0) fail("SIOCGIFFLAGS",r);
	if(!!(rd16(ifr.data)&1)!=up) fail(up?"frequency requires UP":"cache requires DOWN",-16);
}

static usize vendor(u32 sub)
{
	begin(family,NL80211_CMD_VENDOR,0);
	a32(NL80211_ATTR_IFINDEX,want_if); a32(NL80211_ATTR_VENDOR_ID,0x001a11);
	a32(NL80211_ATTR_VENDOR_SUBCMD,sub);
	usize at=used; attr(NL80211_ATTR_VENDOR_DATA,0,0); return at;
}

static void finish_vendor(usize at)
{ ((struct ah *)(tx+at))->size=used-at; request(NONE,0); }

#endif /* HOUJI_NL80211_COMMON_H */
