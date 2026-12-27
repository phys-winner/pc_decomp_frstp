/* Pictures that may drop to the idle rate: the main menu and its still pages, the pause menu, and in a city every
 * picture with a stopped clock and a resting camera, so also the full-screen screens, all of which stop the clock. */
unsigned fp_mobile_picture_still(void);
static unsigned still_ui(CPU *cpu,uint64_t screen){
    test_milliseconds+=100;cpu->rcx=screen;fp_mobile_ui_before(cpu);return fp_mobile_picture_still();
}
static unsigned still_city(CPU *cpu,uint64_t system,uint64_t screen){
    cpu->rcx=system;fp_mobile_camera_before(cpu);return still_ui(cpu,screen);
}
static void check_still_pictures(const CPU *caller,uint64_t system,uint64_t controller){
    CPU cpu=*caller;
    _Alignas(16) unsigned char screen_data[0x3c0]={0},frame[0x280]={0},panel_data[0x3c0]={0},time_system[0x100]={0},clock_data[0x100]={0};
    uint64_t screen=(uintptr_t)screen_data,panel=(uintptr_t)panel_data,clock=(uintptr_t)clock_data,controls[2]={panel,0};
    wr64(screen,GVA(0x141d7b0b0));wr64(screen+0x220,(uintptr_t)frame);wrss((uintptr_t)frame+0x210,1280);wrss((uintptr_t)frame+0x214,720);
    wr64(panel+0x248,screen);wr32(panel+0x1e4,500);wr32(panel+0x1e0,0x10);
    wr64(GVA(0x142a89088),(uintptr_t)controls);wr32(GVA(0x142a89090),1);
    wr64(GVA(0x142b8d800),(uintptr_t)time_system);wr64((uintptr_t)time_system,GVA(0x141e049b0));wr64(GVA(0x142b8b390),clock);
    for(unsigned i=0;i<3;++i)wrss(GVA(0x142b93b74)+i*4,(float[]){1,3,12}[i]);
    wrss(clock+0xd0,1);
    static const struct {const char *name;unsigned still;} pages[]={{"EXT_MAIN_MENU_PANEL",1},{"EXT_SETTINGS_PANEL",1},
        {"EXT_LOADGAME_PANEL",1},{"EXT_SCENARIOS_PANEL",1},{"EXT_ENDLESS_MODE_SELECTION_PANEL",1},{"EXT_ENDLESS_CONFIGURATION_PANEL",1},
        {"EXT_CUSTOM_SCENARIO_PANEL",1},{"EXT_EXPANSIONS_PANEL",0},{"EXT_INGAME_MENU_LOADGAME_PANEL",1},{"EXT_CREDITS_PANEL",0},
        {"EXT_START_SCREEN_PANEL",0},{"EXT_SPLASH_SCREEN_PANEL",0},{"EXT_TECHNOLOGY_PANEL",0},{"SETTINGS_PANEL",0},{"EXT_SETTINGS",0}};
    for(unsigned i=0;i<sizeof(pages)/sizeof(pages[0]);++i){
        wr64(panel+0x1d8,(uintptr_t)pages[i].name);assert(still_ui(&cpu,screen)==pages[i].still);
        wr32(panel+0x1e0,0x12);assert(!still_ui(&cpu,screen));wr32(panel+0x1e0,0x10);                      /* hidden */
        if(strncmp(pages[i].name,"EXT_INGAME",10)){wr32(panel+0x30,2);assert(!still_ui(&cpu,screen));wr32(panel+0x30,0);} /* closed */
        wr8(GVA(0x142982F8D),1);assert(!still_ui(&cpu,screen));wr8(GVA(0x142982F8D),0);                      /* loading */
        assert(still_ui(&cpu,screen)==pages[i].still);
    }
    static const char *const screens[]={"EXT_TECHNOLOGY_PANEL","EXT_SOCIOTECH_PANEL","EXT_ECONOMY_PANEL","EXT_COMPASS_PANEL","EXT_DILEMMA_PANEL"};
    float eye=rdss(controller+0x30);
    for(unsigned i=0;i<sizeof(screens)/sizeof(screens[0]);++i){
        wr64(panel+0x1d8,(uintptr_t)screens[i]);
        still_city(&cpu,system,screen);assert(!still_city(&cpu,system,screen));                              /* the clock runs */
        wr32(clock+0xc0,1);assert(still_city(&cpu,system,screen));
        wrss(controller+0x30,eye+1);assert(!still_city(&cpu,system,screen));assert(still_city(&cpu,system,screen)); /* moves, rests */
        wrss(controller+0x30,eye);assert(!still_city(&cpu,system,screen));assert(still_city(&cpu,system,screen));
        wrss(system+0x228,.5f);assert(!still_city(&cpu,system,screen));wrss(system+0x228,0);                 /* a camera transition */
        wr32(clock+0xc0,0);assert(!still_city(&cpu,system,screen));
    }
    static const char *const moving[]={"EXT_CINEMATICS_PANEL","EXT_CREDITS_PANEL"};
    wr32(clock+0xc0,1);
    for(unsigned i=0;i<2;++i){                                                                             /* move with a stopped clock */
        wr64(panel+0x1d8,(uintptr_t)moving[i]);still_city(&cpu,system,screen);assert(!still_city(&cpu,system,screen));
        wr32(panel+0x30,2);assert(still_city(&cpu,system,screen));wr32(panel+0x30,0);                        /* closed: the city keeps one */
    }
    wr64(panel+0x1d8,(uintptr_t)screens[0]);
    wr32(clock+0xc0,1);assert(still_city(&cpu,system,screen));test_milliseconds+=200;assert(!still_ui(&cpu,screen)); /* the city ended */
    puts("{\"success\":true,\"still_pictures\":true}");
}
