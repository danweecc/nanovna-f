/* Independent, read-only saved plot. The live sweep continues under the
 * menu, so never borrow live samples, marker positions or calibration. */
enum { VIEW_LEFT=12, VIEW_TOP=TRACE_VIEW_TOP, VIEW_BOTTOM=TRACE_VIEW_BOTTOM, VIEW_RADIUS=(VIEW_BOTTOM-VIEW_TOP)/2,
       /* Keep the frequency labels clear of dips near 1:1 SWR. */
       TRACE_AXIS_BOTTOM=VIEW_BOTTOM-20, AXIS_HEIGHT=TRACE_AXIS_BOTTOM-VIEW_TOP };
static int view_x(unsigned i)
{
  return VIEW_LEFT+i*(PLOT_RIGHT_OPEN-12-VIEW_LEFT)/(saved_view.count-1);
}
static int view_coord(unsigned i,int imag)
{
  float v=saved_view.sample[i][imag];
  int c=imag?VIEW_TOP+VIEW_RADIUS:PLOT_RIGHT_OPEN/2;
  return c+(int)(fmaxf(-1,fminf(1,v))*(imag?-VIEW_RADIUS:VIEW_RADIUS));
}

void trace_pick(int x,int y)
{
  view_selected=1;
  int best=INT32_MAX;
  for(unsigned i=0;i<saved_view.count;i++){
    int smith=instrument_mode==MODE_SMITH;
    int dx=(smith?view_coord(i,0):view_x(i))-x;
    int dy=smith?view_coord(i,1)-y:0;
    int d=dx*dx+dy*dy;
    if(d<best){best=d;view_cursor=i;}
  }
}

static void view_axis(int x,int y,const char *s)
{
  nt35510_drawstring(&font_08x15,s,x,y,MUTED,BACK);
}
void trace_plot(const char *name)
{
  unsigned n=saved_view.count;
  if(n<2)return;
  int smith=instrument_mode==MODE_SMITH;
  int right=PLOT_RIGHT_OPEN-12;
  char buf[64],a[20],b[20];
  snprintf(buf,sizeof buf,"%s   %u pts   %s",name,n,mode_unit());
  menu_text(view_selected?name:buf,12,5,INK,BACK);
  unsigned span=saved_view.stop-saved_view.start;
  int low=1,high=2;
  if(smith){
    for(oy=VIEW_TOP;oy<=VIEW_BOTTOM;oy+=TILE){
      prepare_smith_strip(VIEW_RADIUS,VIEW_TOP+VIEW_RADIUS);
      for(int j=0;j<TILE && oy+j<=VIEW_BOTTOM;j++){
        const uint16_t *row=smith_row(j);
        for(int i=1;i<row[0];i+=2)
          nt35510_fill(PLOT_RIGHT_OPEN/2+row[i]-SMITH_X,oy+j,row[i+1]-row[i]+1,1,0x4aeb);
      }
    }
  }else{
    if(instrument_mode==MODE_VNA){
      low=phase_view()?-180:-80;high=phase_view()?180:20;
    }else for(unsigned i=0;i<n;i++){
      float v=scalar(&saved_view,i);
      if(v>high)high=v<=5?5:v<=10?10:20;
    }
    for(int i=0;i<=4;i++){
      int y=VIEW_TOP+i*AXIS_HEIGHT/4;
      nt35510_fill(VIEW_LEFT,y,right-VIEW_LEFT+1,1,0x4aeb);
      snprintf(buf,sizeof buf,"%.4g",high-(high-low)*i*0.25);
      view_axis(VIEW_LEFT+5,y+(i==4?-18:3),buf);
    }
    /* Keep integer-Hz ticks distinct, even on spans shorter than 4 Hz. */
    unsigned divisions=span<4?span:4;
    for(unsigned i=0;i<=divisions;i++){
      int x=VIEW_LEFT+(right-VIEW_LEFT)*i/(divisions?divisions:1);
      nt35510_fill(x,VIEW_TOP,1,AXIS_HEIGHT+1,0x4aeb);
      uint32_t hz=saved_view.start+(uint64_t)span*i/(divisions?divisions:1);
      mhz(buf,sizeof buf,hz,endpoint_digits(hz));
      int width=8*strlen(buf);
      view_axis(limit(x-width/2,VIEW_LEFT+5,right-width-5),TRACE_AXIS_BOTTOM+4,buf);
    }
  }
  int px=0,py=0;
  for(unsigned i=0;i<n;i++){
    int x,y;
    if(smith){x=view_coord(i,0);y=view_coord(i,1);}
    else{
      x=view_x(i);
      float v=fmaxf(low,fminf(high,scalar(&saved_view,i)));
      y=TRACE_AXIS_BOTTOM-(int)((v-low)*AXIS_HEIGHT/(high-low));
    }
    if(i)nt35510_line(px,py,x,y,GOLD);
    if(view_selected && i==view_cursor)nt35510_fill(x-3,y-3,7,7,0x5dff);
    px=x;py=y;
  }
  mhz(a,sizeof a,saved_view.start,endpoint_digits(saved_view.start));
  mhz(b,sizeof b,saved_view.stop,endpoint_digits(saved_view.stop));
  snprintf(buf,sizeof buf,"Range  %s - %s MHz",a,b);
  nt35510_drawstring(&font_10x20,buf,12,VIEW_BOTTOM+9,INK,BACK);
  if(span%(n-1))snprintf(buf,sizeof buf,"Step ~%.*f Hz",span/(n-1)>=1000000000u?1:3,(double)span/(n-1));
  else snprintf(buf,sizeof buf,"Step  %u Hz",span/(n-1));
  group_readout(buf,sizeof buf);
  nt35510_drawstring(&font_10x20,buf,right-10*strlen(buf),
                      VIEW_BOTTOM+9,INK,BACK);
  if(!view_selected)return;
  unsigned hz=saved_view.start+(uint64_t)(saved_view.stop-saved_view.start)*view_cursor/(n-1);
  mhz(a,sizeof a,hz,6);
  float v=scalar(&saved_view,view_cursor);
  if(isfinite(v))snprintf(b,sizeof b,"%.2f",v);
  else strcpy(b,S_INFINITY);
  snprintf(buf,sizeof buf,"%s MHz   %s %s",a,b,mode_unit());
  nt35510_drawstring(&font_12x24,buf,right-12*strlen(buf),9,0x5dff,BACK);
}
