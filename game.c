/* The Night Porter - original PSP horror game */
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "game.h"
#define N 16
#define RGB(r,g,b) (0xFF000000u|((uint32_t)(b)<<16)|((uint32_t)(g)<<8)|(uint32_t)(r))

#include "levels.h"
/* # wall, L lift, K locker, F fuse, B battery, M Porter start */
enum { TITLE, PLAY, PAUSE, CAUGHT, CLEAR, OVER, WIN };
static char map[N][N+1];
static float px,py,pa, mx,my, tx,ty, battery, clockt;
static int fuses, state, lit, chasing, level, lives, hidden, hard;
static float stamina, timer, total, stepT, beatT, hx, hy;
static uint8_t explored[N][N];
static Input prev;
static int nsx, nsy;                 /* Porter start cell */
static float cone[H][W];
static int coneReady;
/* sound: each voice is a countdown in samples */
static volatile int sStep, sBeat, sPick, sScare, sDoor;
static unsigned seed;
static float zbuf[W];

static int rnd(int n){ seed=seed*1103515245u+12345u; return (int)((seed>>16)%(unsigned)n); }
static int solid(int x,int y){ char c; if(x<0||y<0||x>=N||y>=N) return 1; c=map[y][x]; return c=='#'||c=='K'||c=='L'; }

static void place(void){
  px=1.5f; py=1.5f; pa=0; mx=nsx+0.5f; my=nsy+0.5f; tx=mx; ty=my;
  hidden=0; chasing=0; lit=1; stamina=100; timer=0;
}
static void load_level(int n){
  level=n; fuses=0; battery=100;
  memset(explored,0,sizeof explored);
  for(int y=0;y<N;y++){
    memcpy(map[y],LEVELS[n][y],N+1);
    for(int x=0;x<N;x++) if(map[y][x]=='M'){ map[y][x]='.'; nsx=x; nsy=y; }
  }
  place();
}
void game_reset(void){
  if(!coneReady){
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){
      float ux=(x-W/2)/170.0f, uy=(y-H/2)/150.0f, k=1-(ux*ux+uy*uy);
      cone[y][x]=k<0?0:k*1.5f;
    }
    coneReady=1;
  }
  lives=3; total=0; seed=7; load_level(0); state=TITLE; clockt=0;
}

static int sees(float ax,float ay,float bx,float by){
  float dx=bx-ax,dy=by-ay,d=sqrtf(dx*dx+dy*dy);
  int steps=(int)(d*10)+1;
  for(int i=1;i<steps;i++) if(solid((int)(ax+dx*i/steps),(int)(ay+dy*i/steps))) return 0;
  return 1;
}

/* breadth-first search: next cell on the way from monster to target */
static void next_step(int *nx,int *ny){
  int sx=(int)mx,sy=(int)my,gx=(int)tx,gy=(int)ty;
  int q[N*N],from[N*N],h=0,t=0;
  static const int D[4][2]={{1,0},{-1,0},{0,1},{0,-1}};
  *nx=sx; *ny=sy;
  memset(from,-1,sizeof from);
  q[t++]=gy*N+gx; from[gy*N+gx]=gy*N+gx;   /* search backwards from goal */
  while(h<t){
    int c=q[h++],cx=c%N,cy=c/N;
    if(cx==sx&&cy==sy){ *nx=from[c]%N; *ny=from[c]/N; return; }
    for(int i=0;i<4;i++){
      int x=cx+D[i][0],y=cy+D[i][1];
      if(!solid(x,y)&&from[y*N+x]<0){ from[y*N+x]=c; q[t++]=y*N+x; }
    }
  }
}

static void move(float dx,float dy){
  const float r=0.2f;
  if(!solid((int)(px+dx+(dx>0?r:-r)),(int)py)) px+=dx;
  if(!solid((int)px,(int)(py+dy+(dy>0?r:-r)))) py+=dy;
}

static void use_locker(void){
  if(hidden){ hidden=0; sDoor=3000; return; }
  int x=(int)(px+cosf(pa)*0.7f), y=(int)(py+sinf(pa)*0.7f);
  if(x<0||y<0||x>=N||y>=N||map[y][x]!='K') return;
  sDoor=3000; hidden=1; lit=0; hx=px; hy=py;
}

void game_update(const Input *in,float dt){
  Input p=prev; prev=*in;
  int start=in->start&&!p.start, tog=in->light&&!p.light, use=in->use&&!p.use;
  clockt+=dt;
  if(state==TITLE){
    if((in->turn&&!p.turn)) hard=!hard;
    if(start){ load_level(0); state=PLAY; clockt=0; }
    return;
  }
  if(state==PAUSE){ if(start) state=PLAY; return; }
  if(state==CAUGHT){
    timer+=dt;
    if(timer>2){ if(--lives>0){ place(); state=PLAY; clockt=0; } else state=OVER; }
    return;
  }
  if(state==CLEAR){ if(start){ load_level(level+1); state=PLAY; clockt=0; } return; }
  if(state==OVER||state==WIN){ if(start) game_reset(); return; }
  if(start){ state=PAUSE; return; }
  total+=dt;
  if(use) use_locker();
  if(tog&&!hidden) lit=!lit;
  if(battery<=0){ battery=0; lit=0; }
  if(lit) battery-=dt*(hard?1.2f:0.8f); else if(battery<100) battery+=dt*0.25f;

  int moving=!hidden&&(in->fwd||in->strafe);
  int running=moving&&in->run&&stamina>1;
  if(running) stamina-=dt*22; else if(stamina<100) stamina+=dt*12;
  if(!hidden){
    pa+=in->turn*2.4f*dt;
    float sp=(running?2.7f:1.5f)*dt, c=cosf(pa), s=sinf(pa);
    move((c*in->fwd - s*in->strafe)*sp, (s*in->fwd + c*in->strafe)*sp);
  }
  if(moving){ stepT-=dt; if(stepT<=0){ sStep=1500; stepT=running?0.27f:0.48f; } }

  int cx=(int)px,cy=(int)py;
  for(int y=cy-1;y<=cy+1;y++)for(int x=cx-1;x<=cx+1;x++) if(x>=0&&y>=0&&x<N&&y<N) explored[y][x]=1;
  if(map[cy][cx]=='F'){ map[cy][cx]='.'; fuses++; tx=px; ty=py; sPick=9000; }
  if(map[cy][cx]=='B'){ map[cy][cx]='.'; battery+=45; if(battery>100) battery=100; sPick=5000; }
  if(fuses==3&&!hidden){
    int ax=(int)(px+cosf(pa)*0.45f), ay=(int)(py+sinf(pa)*0.45f);
    if(map[ay][ax]=='L'){ state=level<2?CLEAR:WIN; sDoor=12000; return; }
  }

  float dx=px-mx,dy=py-my,d=sqrtf(dx*dx+dy*dy);
  int view=sees(mx,my,px,py);
  int spotted=!hidden&&view&&((lit&&d<8)||d<1.5f);
  int heard=running&&d<(hard?9:7);
  /* hiding in plain sight does not work: he checks the locker */
  if(hidden&&chasing&&view&&d<4){ tx=hx; ty=hy; if(d<0.9f){ state=CAUGHT; timer=0; sScare=30000; } }
  else chasing=spotted;
  if(spotted||heard){ tx=px; ty=py; }
  else if((int)mx==(int)tx&&(int)my==(int)ty){
    int x,y; chasing=0;
    do{ x=rnd(N); y=rnd(N);}while(solid(x,y));
    tx=x+0.5f; ty=y+0.5f;
  }
  int nx,ny; next_step(&nx,&ny);
  float gx=nx+0.5f,gy=ny+0.5f;
  if(nx==(int)px&&ny==(int)py&&!hidden){ gx=px; gy=py; }
  float ex=gx-mx,ey=gy-my,el=sqrtf(ex*ex+ey*ey);
  float msp=((chasing?1.75f:0.9f)+level*0.12f+fuses*0.07f+(hard?0.25f:0))*dt;
  if(el>0.001f){ if(msp>el) msp=el; mx+=ex/el*msp; my+=ey/el*msp; }
  dx=px-mx; dy=py-my; d=sqrtf(dx*dx+dy*dy);
  if(!hidden&&d<0.5f){ state=CAUGHT; timer=0; sScare=30000; }
  beatT-=dt;
  if(d<7&&beatT<=0){ sBeat=2600; beatT=0.3f+d*0.14f; }
}

void game_audio(int16_t *out,int frames){
  static unsigned n=1, t=0;
  for(int i=0;i<frames;i++,t++){
    n=n*1664525u+1013904223u;
    int noise=(int)(n>>20)-2048, v=noise/24;        /* low hiss */
    v+=((t/400)&1)?120:-120;                          /* hum */
    if(sStep>0){ v+=noise*sStep/1500; sStep--; }
    if(sBeat>0){ v+=((t/370)&1?1:-1)*sBeat*3; sBeat--; }
    if(sPick>0){ v+=((t/(sPick>2500?30:20))&1)?2500:-2500; sPick--; }
    if(sDoor>0){ v+=((t/220)&1?900:-900)+noise/2; sDoor--; }
    if(sScare>0){ v+=((t/(25+(t/900)%20))&1?9000:-9000)+noise*3; sScare--; }
    if(v>32000) v=32000;
    if(v<-32000) v=-32000;
    out[2*i]=out[2*i+1]=(int16_t)v;
  }
}

static uint32_t shade(int r,int g,int b,float f){
  if(f>1) f=1;
  if(f<0) f=0;
  return RGB((int)(r*f),(int)(g*f),(int)(b*f));
}
static float light_at(int x,int y,float d){
  float amb=0.55f/(1+d*0.6f);
  if(!lit) return amb*0.7f;
  return amb*0.5f+cone[y][x]/(1+d*d*0.08f);
}

/* 3x5 font */
static void text(uint32_t *fb,int st,int x,int y,int sc,const char *s,uint32_t col){
  static const char *CH="ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/:";
  static const uint16_t G[]={
  0x2BED,0x6BAE,0x3923,0x6B6E,0x79A7,0x79A4,0x396B,0x5BED,0x7497,0x126A,0x5BAD,0x4927,0x5F6D,
  0x6B6D,0x2B6A,0x6BA4,0x2B73,0x6BAD,0x388E,0x7492,0x5B6F,0x5B6A,0x5BFD,0x5AAD,0x5A92,0x72A7,
  0x7B6F,0x2C97,0x73E7,0x72CF,0x5BC9,0x79CF,0x79EF,0x7249,0x7BEF,0x7BCF,0x12A4,0x0410};
  for(;*s;s++,x+=4*sc){
    const char *p=strchr(CH,*s); if(!p) continue;
    uint16_t g=G[p-CH];
    for(int r=0;r<5;r++)for(int c=0;c<3;c++)
      if(g&(1<<(14-r*3-c)))
        for(int j=0;j<sc;j++)for(int i=0;i<sc;i++){
          int X=x+c*sc+i,Y=y+r*sc+j;
          if(X>=0&&X<W&&Y>=0&&Y<H) fb[Y*st+X]=col;
        }
  }
}

static float au_(float u){ return fabsf(u); }

/* kind 0 = Porter, 1 = fuse, 2 = battery */
static void sprite(uint32_t *fb,int st,float sx,float sy,int kind){
  float dx=sx-px,dy=sy-py,c=cosf(pa),s=sinf(pa);
  float depth=dx*c+dy*s, side=-dx*s+dy*c;
  if(depth<0.15f) return;
  float f=W/2/0.66f;
  int cx=(int)(W/2+side/depth*f), h=(int)(f/depth);
  int top=H/2-h/2, w=kind?h/4:h/2;
  if(w>W*3) return;
  if(h<1||w<1) return;
  for(int x=cx-w/2;x<cx+w/2;x++){
    if(x<0||x>=W||zbuf[x]<depth) continue;
    float u=(x-(cx-w/2))/(float)w*2-1;
    for(int y=top<0?0:top;y<top+h&&y<H;y++){
      float v=(y-top)/(float)h, l=light_at(x,y,depth);
      uint32_t col;
      if(kind==2){
        if(v<0.82f||v>0.94f||au_(u)>0.5f) continue;
        col=v<0.85f?RGB(200,200,210):RGB(70,200,90);
      } else if(kind){
        if(v<0.78f||v>0.94f||u<-0.6f||u>0.6f) continue;
        col=(u<-0.3f||u>0.3f)?RGB(200,170,60):RGB(90,230,200);
      } else {
        float au=fabsf(u);
        if(v>0.04f&&v<0.12f&&au<0.28f) col=shade(120,20,30,l+0.1f);          /* cap */
        else if(v>=0.12f&&v<0.27f&&au<0.24f){
          if(v>0.17f&&v<0.195f&&au>0.06f&&au<0.17f) col=RGB(255,210,90);      /* glowing eyes */
          else col=shade(150,160,150,l);
        }
        else if(v>=0.27f&&v<0.72f&&au<0.34f+(v-0.27f)*0.5f){
          if(au<0.05f&&((int)(v*40)%4)==0) col=shade(230,190,80,l+0.1f);      /* buttons */
          else col=shade(70,35,60,l);
        }
        else if(v>=0.29f&&v<0.86f&&au>0.62f&&au<0.76f) col=shade(120,125,120,l); /* long arms */
        else if(v>=0.72f&&au>0.08f&&au<0.3f) col=shade(30,28,40,l);
        else continue;
      }
      fb[y*st+x]=col;
    }
  }
}

static void centre(uint32_t *fb,int st,int y,int sc,const char *m,uint32_t col){
  text(fb,st,(W-(int)strlen(m)*4*sc+sc)/2,y,sc,m,col);
}
static void fill(uint32_t *fb,int st,int x,int y,int w,int h,uint32_t col){
  for(int j=y;j<y+h;j++)for(int i=x;i<x+w;i++) if(i>=0&&i<W&&j>=0&&j<H) fb[j*st+i]=col;
}

void game_render(uint32_t *fb,int st){
  uint32_t white=RGB(220,220,200), red=RGB(230,40,40), green=RGB(60,230,90);
  if(state==TITLE){
    fill(fb,st,0,0,W,H,RGB(12,8,16));
    centre(fb,st,30,7,"THE NIGHT",white);
    centre(fb,st,72,7,"PORTER",red);
    centre(fb,st,128,2,"HE HUNTS YOUR LIGHT AND YOUR FOOTSTEPS",white);
    centre(fb,st,150,2,hard?"MODE: HARD":"MODE: NORMAL",RGB(230,190,60));
    centre(fb,st,176,2,"LEFT/RIGHT: MODE   START: CHECK IN",white);
    centre(fb,st,212,2,"X: RUN   SQUARE: LIGHT   CIRCLE: LOCKER",RGB(130,130,120));
    centre(fb,st,230,2,"L/R: STRAFE   START: PAUSE AND MAP",RGB(130,130,120));
    return;
  }
  if(state==PAUSE){
    fill(fb,st,0,0,W,H,RGB(8,8,12));
    centre(fb,st,6,3,"PAUSED - MAP",white);
    for(int y=0;y<N;y++)for(int x=0;x<N;x++){
      if(!explored[y][x]) continue;
      char t=map[y][x];
      uint32_t col=t=='#'?RGB(100,85,65):t=='L'?green:t=='K'?RGB(70,120,190):t=='F'?RGB(90,230,200):t=='B'?RGB(230,190,60):RGB(35,30,35);
      fill(fb,st,128+x*14,30+y*14,13,13,col);
    }
    fill(fb,st,128+(int)(px*14)-3,30+(int)(py*14)-3,7,7,white);
    centre(fb,st,258,2,"START: RESUME",white);
    return;
  }
  float c=cosf(pa),s=sinf(pa);
  for(int y=0;y<H;y++){
    float d=(H/2.0f)/(fabsf(y-H/2.0f)+1);
    for(int x=0;x<W;x++){
      float l=light_at(x,y,d);
      fb[y*st+x]= y>H/2 ? shade(95,30,35,l) : shade(60,58,70,l);
    }
  }
  for(int x=0;x<W;x++){
    float k=(2.0f*x/W-1)*0.66f, rx=c-s*k, ry=s+c*k;
    int ix=(int)px,iy=(int)py,stx=rx<0?-1:1,sty=ry<0?-1:1,side=0;
    float ddx=fabsf(1/(rx==0?1e-6f:rx)), ddy=fabsf(1/(ry==0?1e-6f:ry));
    float sdx=(rx<0?px-ix:ix+1-px)*ddx, sdy=(ry<0?py-iy:iy+1-py)*ddy;
    do{
      if(sdx<sdy){ sdx+=ddx; ix+=stx; side=0; } else { sdy+=ddy; iy+=sty; side=1; }
    }while(!solid(ix,iy));
    float d=side?sdy-ddy:sdx-ddx; if(d<0.05f) d=0.05f;
    zbuf[x]=d;
    float wx=side?px+d*rx:py+d*ry; wx-=floorf(wx);
    int h=(int)(W/2/0.66f/d), top=H/2-h/2;
    char t=map[iy][ix];
    for(int y=top<0?0:top;y<top+h&&y<H;y++){
      float v=(y-top)/(float)h, l=light_at(x,y,d)*(side?0.8f:1);
      int r=120,g=105,b=80;                                   /* wallpaper */
      if(((int)(wx*8))&1){ r=105; g=92; b=72; }
      if(v>0.66f){ r=70; g=42; b=28; if(((int)(wx*6))&1) r=60; }  /* wood panelling */
      if(t=='K'&&wx>0.2f&&wx<0.8f&&v>0.15f){ r=60; g=95; b=120;
        if(v>0.22f&&v<0.4f&&((int)(v*50)&1)){ r=g=b=15; } }
      if(t=='L'){ r=110; g=115; b=125;
        if(fabsf(wx-0.5f)<0.015f) r=g=b=20;
        if(v<0.1f){ if(fuses==3){r=40;g=220;b=80;} else {r=200;g=30;b=30;} l=1; } }
      fb[y*st+x]=shade(r,g,b,l);
    }
  }
  /* draw sprites far to near */
  float md=(mx-px)*(mx-px)+(my-py)*(my-py);
  for(int pass=0;pass<2;pass++){
    for(int y=0;y<N;y++)for(int x=0;x<N;x++) if(map[y][x]=='F'||map[y][x]=='B'){
      float fd=(x+.5f-px)*(x+.5f-px)+(y+.5f-py)*(y+.5f-py);
      if((pass==0&&fd>=md)||(pass==1&&fd<md)) sprite(fb,st,x+.5f,y+.5f,map[y][x]=='F'?1:2);
    }
    if(!pass) sprite(fb,st,mx,my,0);
  }
  if(hidden){   /* view through the locker slats */
    for(int y=0;y<H;y++) if(y<96||y>176||(y%16)>6) fill(fb,st,0,y,W,1,RGB(10,16,22));
    centre(fb,st,230,2,"HIDDEN - CIRCLE: LEAVE",white);
  } else {
    int ax=(int)(px+c*0.7f), ay=(int)(py+s*0.7f);
    if(ax>=0&&ay>=0&&ax<N&&ay<N&&map[ay][ax]=='K') centre(fb,st,200,2,"CIRCLE: HIDE",white);
    if(ax>=0&&ay>=0&&ax<N&&ay<N&&map[ay][ax]=='L'&&fuses<3) centre(fb,st,200,2,"LIFT NEEDS 3 FUSES",red);
  }
  char buf[]="FUSES 0/3"; buf[6]='0'+fuses;
  text(fb,st,8,8,3,buf,white);
  char fl[]="FLOOR 0  LIVES 0"; fl[6]='1'+level; fl[15]='0'+lives;
  text(fb,st,8,28,2,fl,white);
  text(fb,st,330,8,3,"LIGHT",white);
  fill(fb,st,398,8,(int)battery*7/10,15,RGB(230,190,60));
  fill(fb,st,398,27,(int)stamina*7/10,6,RGB(90,170,230));
  if(clockt<5&&state==PLAY) centre(fb,st,250,2,"FIND 3 FUSES THEN REACH THE LIFT",white);
  if(chasing&&state==PLAY) centre(fb,st,40,3,"HE SEES YOU",red);
  if(state==CAUGHT){   /* he fills the screen */
    fill(fb,st,0,0,W,H,RGB(20,0,0));
    fill(fb,st,120,0,240,50,RGB(120,20,30));
    fill(fb,st,140,50,200,222,RGB(150,160,150));
    fill(fb,st,165,100,50,22,RGB(255,210,90));
    fill(fb,st,265,100,50,22,RGB(255,210,90));
    fill(fb,st,190,185,100,10+(int)(timer*30),RGB(15,0,0));
  }
  if(state==CLEAR){ centre(fb,st,100,4,"FLOOR CLEARED",green); centre(fb,st,160,2,"PRESS START TO RIDE DOWN",white); }
  if(state==OVER){ centre(fb,st,100,4,"CHECKED OUT",red); centre(fb,st,160,2,"PRESS START",white); }
  if(state==WIN){
    int sec=(int)total;
    char tm[]="TIME 00:00";
    tm[5]='0'+(sec/600)%10; tm[6]='0'+(sec/60)%10; tm[8]='0'+(sec%60)/10; tm[9]='0'+sec%10;
    centre(fb,st,90,4,"YOU ESCAPED",green); centre(fb,st,140,3,tm,white); centre(fb,st,180,2,"PRESS START",white);
  }
}
