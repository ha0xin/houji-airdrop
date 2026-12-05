/* SPDX-License-Identifier: GPL-2.0-only
 * Narrow offline-built Wonder test client. No libc, firmware, link-up or retries.
 */
#define WONDER_PROBE_FULL
#include "nl80211-common.h"

static void frequency(u32 freq)
{ usize at=vendor(1); a32(1,freq); a16(2,0); finish_vendor(at); }
static void help(void)
{
	out("Wonder probe (no link-up or retries)\n"
	    "  list | reg [phy] | wiphy <phy> | create <phy>\n"
	    "  cache <phy> <ifindex> <MHz> <CC> <unicast-BSSID>\n"
	    "  freq <phy> <ifindex> <MHz>\n"
	    "Writes require wiphy=wonder and interface=wonder0, type passive monitor.\n");
}
static int base_app(int argc,char **argv)
{
	enum { LIST_OP,REG_OP,WIPHY_OP,CREATE_OP,CACHE_OP,FREQ_OP } op;
	u32 freq=0; u8 bssid[6]={0}; const char *country=0;
	if(argc==2&&equal(argv[1],"--help")) { help(); return 0; }
	if(argc==2&&equal(argv[1],"list")) op=LIST_OP;
	else if((argc==2||argc==3)&&equal(argv[1],"reg")) op=REG_OP;
	else if(argc==3&&equal(argv[1],"wiphy")) op=WIPHY_OP;
	else if(argc==3&&equal(argv[1],"create")) op=CREATE_OP;
	else if(argc==7&&equal(argv[1],"cache")) op=CACHE_OP;
	else if(argc==5&&equal(argv[1],"freq")) op=FREQ_OP;
	else { help(); return 2; }
	if(op>=WIPHY_OP) want_phy=decimal(argv[2],0x7fffffff);
	if(op==REG_OP&&argc==3) want_phy=decimal(argv[2],0x7fffffff);
	if(op>=CACHE_OP) {
		want_if=decimal(argv[3],0x7fffffff); freq=decimal(argv[4],7125);
		if(!want_if||freq<2300) fail("invalid ifindex/frequency",-22);
	}
	if(op==CACHE_OP) {
		country=argv[5];
		if(len(country)!=2||!((country[0]>='A'&&country[0]<='Z'&&country[1]>='A'&&country[1]<='Z')||
				    equal(country,"00"))) fail("country requires AA or 00",-22);
		mac(argv[6],bssid);
	}
	connect_netlink();
	if(op==LIST_OP) {
		begin(family,NL80211_CMD_GET_WIPHY,1); attr(NL80211_ATTR_SPLIT_WIPHY_DUMP,0,0); request(LIST,1);
	} else if(op==REG_OP) {
		/* Read-only: permit the physical QCA wiphy as well as Wonder. */
		begin(family,NL80211_CMD_GET_REG,0);
		if(argc==3) a32(NL80211_ATTR_WIPHY,want_phy);
		request(REG,0);
	} else {
		show_channels=op==WIPHY_OP; verify_phy();
		if(op==CREATE_OP) {
			begin(family,NL80211_CMD_NEW_INTERFACE,0); a32(NL80211_ATTR_WIPHY,want_phy);
			attr(NL80211_ATTR_IFNAME,"wonder0",8); a32(NL80211_ATTR_IFTYPE,NL80211_IFTYPE_MONITOR);
			request(NONE,0);
		} else if(op>=CACHE_OP) {
			verify_interface(op==FREQ_OP);
			frequency(freq);
			if(op==CACHE_OP) {
				usize at=vendor(2); a32(1,0);
				usize nested=used; attr(2|0x8000,0,0); a8(1,1); attr(2,bssid,6);
				((struct ah *)(tx+nested))->size=used-nested; finish_vendor(at);
				at=vendor(3); a32(1,1); a16(2,0); a32(3,0); a8(4,1); a8(5,0); finish_vendor(at);
				at=vendor(4); attr(1,country,3); finish_vendor(at);
			}
		}
	}
	call(SC_CLOSE,sock,0,0,0,0,0); return 0;
}

/* One passive monitor named wonder0 satisfies Wonder's RX device lookup.
 * No station is opened. All transmissions are explicit and bounded.
 */
static void software_channel(u32 freq)
{
    begin(family,NL80211_CMD_SET_WIPHY,0);
    a32(NL80211_ATTR_IFINDEX,want_if);
    a32(NL80211_ATTR_WIPHY_FREQ,freq);
    a32(NL80211_ATTR_CENTER_FREQ1,freq);
    a32(NL80211_ATTR_CHANNEL_WIDTH,NL80211_CHAN_WIDTH_20);
    request(NONE,0);
    got_if=0;verify_interface(1);
    if(observed_freq!=freq||observed_width!=NL80211_CHAN_WIDTH_20)
        fail("software channel readback mismatch",-5);
}
static void transmit_test(const u8 source[6])
{
    /* Ordinary directed probe requests for a nonexistent test SSID.
     * No Apple identity, deauthentication, user file or unicast peer.
     */
    u8 packet[52]={0};packet[2]=8;packet[8]=0x40;
    memset(packet+12,0xff,6);memcpy(packet+18,source,6);memset(packet+24,0xff,6);
    packet[32]=0;packet[33]=13;memcpy(packet+34,"houji-tx-test",13);
    packet[47]=1;packet[48]=3;packet[49]=0x8c;packet[50]=0x98;packet[51]=0xb0;
    struct { u16 family,protocol; int index; u16 hatype; u8 pkttype,halen,addr[8]; }
        ll={17,0x0300,(int)want_if,0,0,0,{0}};
    _Static_assert(sizeof(ll)==20,"sockaddr_ll ABI");
    long fd=call(SC_SOCKET,17,3|0x80000|0x800,0x0300,0,0,0);
    if(fd<0)fail("packet socket",fd);
    long r=call(SC_BIND,fd,(long)&ll,sizeof(ll),0,0,0);
    if(r<0)fail("packet bind",r);
    for(int i=1;i<=3;i++) {
        packet[30]=(u8)(i<<4);
        r=call(SC_SENDTO,fd,(long)packet,sizeof(packet),0,0,0);
        if(r!=sizeof(packet))fail("packet send",r);
    }
    call(SC_CLOSE,fd,0,0,0,0,0);
    out("submitted=3 bytes_each=52; socket acceptance is NOT RF/ACK evidence\n");
}
/* Independent receiver test: fixed unique SSID, 12 seconds, no association service. */
static usize beacon_packet(u8 *p, const u8 source[6], unsigned sequence, unsigned long tsf)
{
    memset(p,0,128);p[2]=8;p[8]=0x80;
    memset(p+12,0xff,6);memcpy(p+18,source,6);memcpy(p+24,source,6);
    p[30]=(u8)(sequence<<4);p[31]=(u8)(sequence>>4);
    for(int i=0;i<8;i++)p[32+i]=(u8)(tsf>>(8*i));
    p[40]=50;p[42]=1;p[43]=4; /* 50 TU, ESS + short slot; no privacy */
    const char name[]="houji-s36-7c92";
    usize n=44;p[n++]=0;p[n++]=sizeof(name)-1;
    memcpy(p+n,name,sizeof(name)-1);n+=sizeof(name)-1;
    const u8 ies[]={1,8,0x8c,0x12,0x98,0x24,0xb0,0x48,0x60,0x6c,
                   3,1,36,5,4,0,1,0,0};
    memcpy(p+n,ies,sizeof(ies));return n+sizeof(ies);
}
static void beacon_test(const u8 source[6])
{
    struct { u16 family,protocol; int index; u16 hatype; u8 pkttype,halen,addr[8]; }
        ll={17,0x0300,(int)want_if,0,0,0,{0}};
    long fd=call(SC_SOCKET,17,3|0x80000|0x800,0x0300,0,0,0);
    if(fd<0)fail("packet socket",fd);
    long r=call(SC_BIND,fd,(long)&ll,sizeof(ll),0,0,0);
    if(r<0)fail("packet bind",r);
    long end=millis()+12000;unsigned sent=0;
    while(sent<240&&millis()<end) {
        u8 p[128];usize n=beacon_packet(p,source,sent+1,(unsigned long)millis()*1000);
        r=call(SC_SENDTO,fd,(long)p,n,0,0,0);
        if(r!=(long)n)fail("beacon send",r);
        sent++;
        long delay[2]={0,50000000};
        r=call(SC_NANOSLEEP,(long)delay,0,0,0,0,0);
        if(r<0)fail("beacon delay",r);
    }
    call(SC_CLOSE,fd,0,0,0,0,0);
    out("beacon_submitted=");number(sent);out(" ssid=houji-s36-7c92 freq=5180; receiver evidence required\n");
}

static int app(int argc,char **argv)
{
    if(argc==2&&equal(argv[1],"beacon-dump")) {
        u8 packet[128],source[6]={2,0x73,0x36,0x7c,0x92,1};
        usize n=beacon_packet(packet,source,1,12345678);
        call(SC_WRITE,1,(long)packet,n,0,0,0);return 0;
    }
    int beacon=argc==6&&equal(argv[1],"beacon");
    int channel=argc==5&&equal(argv[1],"channel");
    int info=argc==4&&equal(argv[1],"info");
    int send=argc==6&&equal(argv[1],"tx");
    if(!channel&&!info&&!send&&!beacon)return base_app(argc,argv);
    want_phy=decimal(argv[2],0x7fffffff);want_if=decimal(argv[3],0x7fffffff);
    if(!want_if)fail("invalid interface index",-22);
    u32 freq=0;u8 source[6]={0};
    if(!info){freq=decimal(argv[4],7125);if(freq!=2437&&freq!=5745&&freq!=5180)fail("unsupported test channel",-22);}
    if(send||beacon)mac(argv[5],source);
    if(beacon&&freq!=5180)fail("beacon only on test channel 36",-22);
    connect_netlink();verify_phy();verify_interface(1);
    if(channel)software_channel(freq);
    if(send||beacon) {
        if(observed_freq!=freq||observed_width!=NL80211_CHAN_WIDTH_20)
            fail("TX requires matching software channel",-16);
        if(beacon)beacon_test(source);else transmit_test(source);
    }
    call(SC_CLOSE,sock,0,0,0,0,0);return 0;
}

#ifdef SELFTEST
static int selftest(void)
{
	u8 test[8]={4,0,1,0,4,0,2,0}, bssid[6]; usize n=0;
	if(!attr_stream(test,8)||attr_stream(test,7)||attr_stream(test+1,7)) return 10;
	if(!find(test,8,2,&n)||n||find(test,8,3,&n)) return 11;
	test[0]=3; if(attr_stream(test,8)) return 12;
	test[0]=9; if(attr_stream(test,8)) return 13;
	test[0]=5; if(!attr_stream(test,8)) return 14;
	if(decimal("2147483647",0x7fffffff)!=0x7fffffff) return 15;
	mac("02:00:00:00:00:01",bssid); if(bssid[0]!=2||bssid[5]!=1) return 16;
	begin(42,NL80211_CMD_VENDOR,0); usize at=used; attr(2|0x8000,0,0);
	a16(2,0); ((struct ah *)(tx+at))->size=used-at;
	if(!attr_stream(tx+20,used-20)||used!=32||rd32(tx+28)!=0) return 17;
	if(!str_attr((const u8 *)"wonder",7,"wonder")||str_attr((const u8 *)"wonder",6,"wonder")) return 18;
	u8 ack[36]={0}; struct nh orig={20,42,1,9,0}; int error=1;
	memcpy(ack+20,&orig,16);
	if(!ack_parse(ack,36,42,9,&error)||error) return 19;
	if(ack_parse(ack,35,42,9,&error)||ack_parse(ack,36,43,9,&error)||
	   ack_parse(ack,36,42,10,&error)) return 20;
	int denied=-16; memcpy(ack+16,&denied,4);
	if(!ack_parse(ack,36,42,9,&error)||error!=-16) return 21;
	denied=1; memcpy(ack+16,&denied,4); if(ack_parse(ack,36,42,9,&error)) return 22;
	out("SELFTEST PASS: ACK error/sequence/type/length, attributes, padding, inputs and identity\n"); return 0;
}
#endif
__attribute__((used,noreturn)) void entry(long *stack)
{
#ifdef SELFTEST
	(void)stack; leave(selftest());
#else
	leave(app((int)stack[0],(char **)(stack+1)));
#endif
}
#ifdef __aarch64__
__asm__(".global _start\n_start:\nmov x0, sp\nbl entry\n");
#else
__asm__(".global _start\n_start:\nmov %rsp, %rdi\nand $-16, %rsp\ncall entry\n");
#endif
