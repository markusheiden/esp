"""Cuts the hardware-independent part (constants, polarity test, strip task) out of ../main/light_driver.cpp for
sim.cpp. Run from this folder: python3 gen.py && c++ -std=gnu++17 -o /tmp/ledsim sim.cpp && /tmp/ledsim"""
src=open('../main/light_driver.cpp').read()
a=src.index('/* ---------------------------------------------------------------- constants */')
b=src.index('/* ---------------------------------------------------------------- Matter thread */')
s=src[a:b]
i=s.index('static adc_cali_handle_t make_cali'); j=s.index('/* LED_ISENSE in uV.'); s=s[:i]+s[j:]
i=s.index('/* Runs in the Matter thread: the strip switched itself off'); j=s.index('static void strip_task'); s=s[:i]+'static void fault_work(intptr_t){ g_fault=true; s_cmd_target=0; }\n'+s[j:]
s=s.replace('LogErrorOnFailure(chip::DeviceLayer::PlatformMgr().ScheduleWork(fault_work, 0));','fault_work(0);')
open('body.inc','w').write(s)
