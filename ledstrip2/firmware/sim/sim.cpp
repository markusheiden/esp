/* Runs probe() and strip_task() from ../main/light_driver.cpp on a computer against a simple model: converter with
 * 0.479 Ohm droop, bridge chip (0.28 Ohm, cut-off at 2.7 A), 1 ms filter, ADC noise, strips as diode + resistor.
 * The current's ADC range clips at its end; g_adc_err = -1..1 adds that share of the datasheet's total error of the
 * range to every reading above 5 mV, i.e. as if the zero measurement could not see it (worst case).
 * It shows whether the logic ends in the right state, not how the real board behaves. "awake" is the share of the last
 * second in which the PM lock kept the chip out of light sleep; the model also checks that every rest keeps the PWM
 * running or holds the pins, whichever the strip needs. Usage: see gen.py. */
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>
#define CONFIG_PM_ENABLE 1
#define CONFIG_PM_LIGHT_SLEEP_CALLBACKS 1
#define CONFIG_LK_STRIP_PWM_HZ 23437
#define CONFIG_LK_STRIP_MIN_PULSE_NS 600
#define CONFIG_LK_STRIP_LIMIT_MA 1000
#define CONFIG_LK_STRIP_MAX_MA 100
#define CONFIG_LK_STRIP_MIN_REG_PCT 10
#define CONFIG_LK_STRIP_VMAX_MV 4800
#define CONFIG_LK_STRIP_PROBE_MV 2000
#define CONFIG_LK_GPIO_LED_EN 14
typedef int ledc_mode_t, ledc_timer_t, ledc_channel_t, ledc_timer_bit_t, gpio_num_t, esp_err_t, adc_channel_t, adc_atten_t; typedef void *adc_cali_handle_t, *adc_oneshot_unit_handle_t, *SemaphoreHandle_t, *esp_timer_handle_t;
typedef void *TaskHandle_t, *esp_pm_lock_handle_t; typedef uint32_t TickType_t;
#define nullptr_i 0
enum {LEDC_LOW_SPEED_MODE, LEDC_TIMER_0=0, LEDC_CHANNEL_0=0, LEDC_CHANNEL_1=1, LEDC_TIMER_10_BIT=10, ADC_ATTEN_DB_0=0, ADC_ATTEN_DB_2_5=1, ADC_ATTEN_DB_6=2, ADC_ATTEN_DB_12=3, ESP_OK=0, I2C_DEV_DAC=2};
typedef enum { STRIP_UNKNOWN = 0, STRIP_DIR_A = 1, STRIP_DIR_B = 2, STRIP_ANTIPARALLEL = 3, STRIP_OPEN = 4, STRIP_SHORT = 5 } strip_kind_t;
#define pdMS_TO_TICKS(x) (x)
#define portMAX_DELAY 0xffffffff
#define pdTRUE 1
static bool g_fault, g_quiet; static double T=0; struct Stop{};
#define LOG(...) do{ if(!g_quiet){printf("   %7.0f ms  ",T); printf(__VA_ARGS__); puts("");} }while(0)
#define ESP_LOGI(t,...) LOG(__VA_ARGS__)
#define ESP_LOGW(t,...) LOG(__VA_ARGS__)
#define ESP_LOGE(t,...) LOG(__VA_ARGS__)
#define esp_err_to_name(e) "x"
/* --- model --- */
struct Dir{ double vk, r; bool conducts; };              // I = softplus((v-vk)/s)*s/r
struct Strip{ Dir a,b; double shortR=-1; double seriesR=0; } g_strip;
static double m_vset=4.99, m_is=0, m_vled=0; static uint32_t da,ha,db,hb; static bool m_en; static uint16_t m_code; static double g_peak=0; static int g_trips=0;
static double strip_i(const Dir&d,double v){ if(!d.conducts) return 0; double s=.04; double x=(v-d.vk)/s; return (x>30?x:log1p(exp(x)))*s/d.r; }
static double on_current(const Dir&d,bool&trip){ const double rs=0.479+0.28+0.05+0.06; trip=false;
  if(g_strip.shortR>=0){ double raw=m_vset/(0.39+g_strip.shortR); if(raw>2.7){trip=true; return raw*1.3e-6/1e-3;} return m_vset/(rs+g_strip.shortR);} 
  double lo=0,hi=m_vset/rs; for(int k=0;k<60;k++){double i=(lo+hi)/2; if(strip_i(d,m_vset-i*(rs+g_strip.seriesR))>i) lo=i; else hi=i;} return lo; }
static uint32_t g_period;
static void step(double ms){ // exact exponential filter
  double i=0; double fa=(double)da/g_period, fb=(double)db/g_period; bool t1=false,t2=false;
  if(m_en){ double ia=da?on_current(g_strip.a,t1):0, ib=db?on_current(g_strip.b,t2):0; i=ia*fa+ib*fb; if(!t1&&!t2) g_peak=std::max(g_peak,std::max(ia,ib)); if(t1||t2) g_trips++; }
  m_vled = m_en? m_vset-0.479*i:0; m_is=(m_en?i:0)+(m_is-(m_en?i:0))*exp(-ms/1.0); T+=ms; }
static std::vector<std::pair<double,std::function<void()>>> g_ev; static size_t g_evi; static double g_end; static uint32_t g_notify;
static int g_lock=0; static double g_awake_ms=0; /* PM lock against light sleep */
static void vTaskDelay(uint32_t ms){ for(uint32_t k=0;k<ms;k++){ step(1); if(g_lock&&T>g_end-1000) g_awake_ms++; while(g_evi<g_ev.size()&&g_ev[g_evi].first<=T){ g_ev[g_evi++].second(); } if(T>=g_end) throw Stop(); } }
/* light sleep */
enum {ESP_SLEEP_DIG_USE_XTAL_MODE, ESP_SLEEP_CLOCK_LEDC=0, ESP_SLEEP_CLOCK_IOMUX=1, ESP_SLEEP_CLOCK_OPTION_GATE=0, ESP_SLEEP_CLOCK_OPTION_UNGATE=1, ESP_PD_DOMAIN_TOP=0, ESP_PD_DOMAIN_MODEM=1, ESP_PD_OPTION_OFF=0, ESP_PD_OPTION_ON=1};
static int g_xtal=0, g_icg[2]={0,0}, g_pd[2]={0,0}; static bool g_bad=false;
static void bad(const char*what){ if(!g_bad) printf("   ERROR at %.0f ms: %s\n",T,what); g_bad=true; }
static void esp_pm_lock_acquire(void*){ if(++g_lock!=1) bad("lock taken twice"); }
static void esp_pm_lock_release(void*){ if(--g_lock!=0) bad("lock released twice"); }
static void esp_sleep_sub_mode_config(int,bool on){ g_xtal+=on?1:-1; }
static void esp_sleep_clock_config(int c,int o){ g_icg[c]+=o?1:-1; }
static void esp_sleep_pd_config(int d,int o){ g_pd[d]+=o?1:-1; }
static void check_sleep(); /* below, needs the variables of the driver */
static uint32_t ulTaskNotifyTake(int,uint32_t ms){ for(uint32_t t=0;!g_notify;t++){ if(t>=ms) return 0; if(!g_lock) check_sleep(); vTaskDelay(1); } g_notify=0; return 1; }
static void xTaskNotifyGive(TaskHandle_t){ g_notify++; }
static void esp_rom_delay_us(int us){ step(us/1000.0); }
static void gpio_set_level(int,int v){ m_en=v; }
static int p_duty[2], p_hp[2]; static void ledc_set_duty_with_hpoint(int,int c,uint32_t d,uint32_t h){p_duty[c]=d;p_hp[c]=h;}
static void ledc_update_duty(int,int c){ if(c){db=p_duty[1];hb=p_hp[1];}else{da=p_duty[0];ha=p_hp[0];} }
static int i2c_write(int,const uint8_t*b,size_t n){ if(n==2&&(b[0]&0x30)==0){ m_code=(b[0]<<8)|b[1]; m_vset=4.99-m_code*3.3/4095; } return ESP_OK; }
static int i2c_read_raw(int,uint8_t*,size_t){return -1;}
static int adc_uv(adc_channel_t ch,adc_atten_t,adc_cali_handle_t,int n);
static double g_adc_err=0; static const double k_adc_err[]={7,8,12,23}, k_adc_top[]={1000,1300,1900,3300}; /* ESP32-H2 datasheet */
static void isense_set_atten(adc_atten_t);
#include "body.inc"
static void isense_set_atten(adc_atten_t a){ if(a!=s_atten_i&&!g_quiet) LOG("range of the current measurement %d -> %d",s_atten_i,a); s_atten_i=a; }
static void check_sleep(){ if(g_pd[0]!=g_pd[1]) bad("only one power domain kept on");
  const bool all=g_xtal==1&&g_icg[0]==1&&g_icg[1]==1&&g_pd[0]==1, none=!g_xtal&&!g_icg[0]&&!g_icg[1]&&!g_pd[0];
  if(!m_en){ if(!none||s_hold_pins) bad("something kept on in standby"); return; }
  if(s_chopping?!all||s_hold_pins:!none||!s_hold_pins) bad("PWM or pins not kept in light sleep"); }
static int adc_mv1(adc_channel_t ch){ double n=(rand()%200-100)/100.0; double v= m_vled*1000*470/1470;
  if(ch==1){ v=m_is*1250+3; if(v>5) v+=g_adc_err*k_adc_err[s_atten_i]; v=std::min(std::max(v,0.0),k_adc_top[s_atten_i]); } return (int)lround(v+n*1.2); }
static int adc_uv(adc_channel_t ch,adc_atten_t,adc_cali_handle_t,int n){ int a=0; for(int i=0;i<n;i++) a+=adc_mv1(ch); return a*1000/n; }
static void cmd(uint8_t level,uint32_t ms){ uint32_t l=level; s_cmd_target=l?(uint32_t)std::max<uint64_t>(1,(uint64_t)l*l*k_b_max/(254u*254u)):0; s_cmd_fade_ms=ms; s_cmd_gen++; xTaskNotifyGive(nullptr); }
static void run(const char*name,Strip st,int imax,std::vector<std::pair<double,std::function<void()>>> ev,double end){
  g_strip=st; s_imax_ma=imax; T=0; g_ev=ev; g_evi=0; g_end=end; g_notify=0; g_fault=false; m_en=false; da=db=0; m_is=0; g_peak=0; g_trips=0; s_cmd_target=0; s_cmd_mix=500; s_kind=0; s_v_at_min_mv=0; s_dac_code=0xFFFF; g_period=k_period; g_lock=g_xtal=g_icg[0]=g_icg[1]=g_pd[0]=g_pd[1]=0; g_awake_ms=0; g_bad=false; s_hold_pins=false;
  printf("== %s (Imax %d)\n",name,imax); try{ strip_task(nullptr);}catch(Stop&){}
  bool t; double pk = (da?on_current(g_strip.a,t):0), pb=(db?on_current(g_strip.b,t):0);
  printf("   end: kind %d en %d fault %d  avg %.2f mA (on A %.1f / B %.1f mA, share A %.4f B %.4f)  vset %.2f V, highest current %.0f mA, trips %d, awake %.0f %%%s\n",s_kind.load(),m_en,g_fault,((m_en?pk:0)*da/g_period+(m_en?pb:0)*db/g_period)*1000,pk*1000,pb*1000,(double)da/g_period,(double)db/g_period,m_vset,g_peak*1000,g_trips,g_awake_ms/10,!m_en?"":s_chopping?" (rests with PWM)":" (rests with held pins)"); }
int main(){ s_ch_i=1; s_ch_v=2; 
  Dir no{0,1,false}; auto on=[](int l){return std::make_pair(10.0,std::function<void()>([l]{cmd(l,500);}));};
  auto at=[](double t,std::function<void()> f){return std::make_pair(t,f);};
  Dir w{2.75,2.0,true}, small{2.8,20,true}, big{2.7,1.0,true}, red{1.72,2.5,true}, amber{1.62,.6,true}, hi{2.9,60,true}, col1{2.7,2,true}, col2{2.9,2,true}, usbR{2.8,3.3,true};
  run("ordinary A, full",{w,no},100,{on(254)},4000);
  run("ordinary B, full",{no,w},100,{on(254)},4000);
  run("ordinary A, level 90 (12.6 %)",{w,no},100,{on(90)},4000);
  run("ordinary A, level 40",{w,no},100,{on(40)},4000);
  run("ordinary A, level 1",{w,no},100,{on(1)},4000);
  run("small string 20 Ohm, full",{small,no},50,{on(254)},4000);
  run("resistive string 60 Ohm, full",{hi,no},20,{on(254)},8000);
  run("resistive string 60 Ohm, Imax 1000",{hi,no},1000,{on(254)},4000);
  run("USB string, 1 A",{usbR,no},1000,{on(254)},6000);
  run("large string 1 Ohm, 1 A",{big,no},1000,{on(254)},6000);
  run("red string",{red,no},100,{on(254)},4000);
  run("large amber string",{amber,no},100,{on(254)},4000);
  run("anti-parallel white",{w,w},100,{on(254)},4000);
  run("anti-parallel white, level 40",{w,w},100,{on(40)},4000);
  run("anti-parallel, 0.2 V apart",{col1,col2},100,{on(254)},4000);
  run("anti-parallel, 0.2 V apart, mix to B",{col1,col2},100,{on(254),at(2500,[]{s_cmd_mix=0; xTaskNotifyGive(nullptr);})},6000);
  run("open",{no,no},100,{on(254)},4000);
  run("short 0 Ohm",{no,no,0.0},100,{on(254)},4000);
  run("short 0.3 Ohm",{no,no,0.3},100,{on(254)},4000);
  run("short 1 Ohm",{no,no,1.0},100,{on(254)},4000);
  run("short 0 Ohm, Imax 1000",{no,no,0.0},1000,{on(254)},4000);
  run("resistor 22 Ohm",{no,no,22},100,{on(254)},4000);
  run("unplugged while lit",{w,no},100,{on(254),at(2000,[=]{g_strip={no,no};})},6000);
  run("shorted while lit",{w,no},100,{on(254),at(2000,[=]{g_strip={no,no,0.0};})},6000);
  run("anti-parallel, shorted while lit",{w,w},100,{on(254),at(2000,[=]{g_strip={no,no,0.0};})},6000);
  run("other strip plugged in while lit",{w,no},100,{on(254),at(2000,[=]{g_strip={no,w};})},6000);
  run("shorted 1 Ohm while lit",{w,no},100,{on(254),at(2000,[=]{g_strip={no,no,1.0};})},6000);
  { std::vector<std::pair<double,std::function<void()>>> ev{on(254)}; /* LEDs warm up: 0.1 V less within 60 s */
    for(int k=1;k<=100;k++) ev.push_back({2000.0+600*k,[=]{ Dir d=w; d.vk-=0.001*k; g_strip={d,no}; }});
    run("forward voltage drifts",{w,no},100,ev,64000); }
  run("off again",{w,no},100,{on(254),at(2000,[]{cmd(0,500);})},4000);
  for(double e:{-1.0,1.0}){ g_adc_err=e; printf("-- ADC error %+.0f %% of the datasheet limit\n",e*100);
    run("ordinary A, level 90 (12.6 %)",{w,no},100,{on(90)},4000);
    run("ordinary A, level 40",{w,no},100,{on(40)},4000);
    run("small string, Imax 20, full",{small,no},20,{on(254)},4000);
    run("USB string, 1 A",{usbR,no},1000,{on(254)},6000);
    run("short 1 Ohm",{no,no,1.0},100,{on(254)},4000); }
  g_adc_err=0;
  { std::vector<std::pair<double,std::function<void()>>> ev{on(254)}; int ma=100; double t=2000; /* 5 % every 0.25 s, as with the buttons */
    for(;ma<1000;t+=250){ ma=std::min(1000,ma+ma/20); int v=ma; ev.push_back({t,[v]{s_imax_ma=v; xTaskNotifyGive(nullptr);}}); }
    for(t+=1000;ma>100;t+=250){ ma=std::max(100,ma-ma/20); int v=ma; ev.push_back({t,[v]{s_imax_ma=v; xTaskNotifyGive(nullptr);}}); }
    run("Imax 100 -> 1000 -> 100 with the buttons",{big,no},100,ev,t+1000); }
  run("level 40 -> 90 -> 40, chopped and steady",{w,no},100,{on(40),at(3000,[]{cmd(120,200);}),at(6000,[]{cmd(40,200);})},9000);
  run("full -> level 20 -> full",{w,no},100,{on(254),at(2000,[]{cmd(20,200);}),at(4000,[]{cmd(254,200);})},6000);
}
