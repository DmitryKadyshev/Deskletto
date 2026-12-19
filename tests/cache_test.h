static void write_test_file(const char *path,const void *data,size_t len) {
    FILE *f=fopen(path+3,"wb");
    assert(f && fwrite(data,1,len,f)==len && !fclose(f));
}
static void cache_test(void) {
    voice_config_t v={.tts={.base="https://example.org",.model="model"},.voice="eve",.speed=100};
    phrase_file_t file,other;
    assert(phrase_file(&file,0,false,&v));
    char hash[65];
    for (int i=0;i<32;i++) sprintf(hash+i*2,"%02x",file.key[i]);
    assert(!strcmp(hash,"800155bdfba65354712129d46ed0bbac0047d4002e09c570c6a7444852e15798"));
    strcpy(v.tts.key,"test");
    assert(phrase_file(&other,0,false,&v) && !memcmp(file.key,other.key,32));
    assert(phrase_file(&other,1,false,&v) && memcmp(file.key,other.key,32));
    assert(!phrase_open(&file) && !busy);
    assert(f_mkdir(CACHE_DIR)==FR_OK);
    uint8_t bytes[47]={'K','A','C','1'};
    memcpy(bytes+4,file.key,32);
    bytes[36]=2;
    bytes[45]=1;
    uint32_t crc=esp_crc32_le(0,bytes+44,2);
    memcpy(bytes+40,&crc,4);
    write_test_file(file.path,bytes,46);
    assert(!phrase_open(&file));
    write_test_file(CACHE_ID,cache_owner,sizeof cache_owner-1);
    memcpy(other.path,file.path,sizeof file.path);
    assert(!strcmp(phrase_check(&other),"outdated"));
    assert(phrase_open(&file)==2);
    uint8_t pcm[2];
    assert(storage_read(pcm,2)==2 && pcm[1]==1);
    phrase_close();
    int offsets[]={3,4,36,40,45};
    for (unsigned i=0;i<5;i++) {
        bytes[offsets[i]]^=1;
        write_test_file(file.path,bytes,46);
        assert(!strcmp(phrase_check(&file),offsets[i]==4 ? "outdated" : "corrupt"));
        assert(!phrase_open(&file) && !busy);
        bytes[offsets[i]]^=1;
    }
    for (int i=45;i<=47;i+=2) {
        write_test_file(file.path,bytes,i);
        assert(!phrase_open(&file));
    }
}

static void replacement_test(void) {
    phrase_file_t f;
    assert(phrase_file(&f,2,true,voice_config()));
    free_count=180;
    assert(phrase_begin(&f) && !busy);
    free_count=900000;
    assert(!phrase_begin(&f) && storage_write("12",2) && phrase_end(&f,true));
    for (int fault=1;fault<=5;fault++) {
        assert(!phrase_begin(&f));
        bad_write=fault==3;
        bool written=storage_write("3456",4);
        close_fail=fault==4;
        bad_read=fault==5;
        rename_fail=fault<=2 ? fault : 0;
        assert(!phrase_end(&f,written) && !busy);
        bad_write=bad_read=close_fail=false;
        sd_card_boot(PIN_SD_CS);
        assert(phrase_open(&f)==2);
        phrase_close();
        assert(!phrase_begin(&f) && storage_write("12",2) && phrase_end(&f,true));
    }
}
static void job_counts(void) {
    requests=played=0;
    generating=true;
    assert(phrase_start(7,true,false) && requests==0);
    assert(phrase_start(7,false,false) && requests==3 && !played);
    assert(phrase_start(7,false,false) && requests==3);
    assert(phrase_start(2,false,true) && requests==4);
    running=true;
    assert(!phrase_start(7,false,true));
    running=false;
}
static void job_errors(void) {
    job_counts();
    stop_on_open=true;
    assert(phrase_start(7,false,true) && requests==5 && !strcmp(outcome,"stopped"));
    stop_on_open=false;
    ui_set_language(UI_LANG_RU);
    assert(!same_profile());
    ui_set_language(UI_LANG_EN);
    for (int i=0;i<3;i++) {
        http_status=(int[]){401,403,429}[i];
        assert(phrase_start(7,false,true) && requests==6u+i && !busy && !leased);
        assert(!strcmp(outcome,i==2 ? "provider_limit" : "provider_auth_error"));
    }
    http_status=200;
}
static void job_test(void) {
    job_errors();
    assert(phrase_start(7,false,false) && requests==8 && !played);
    char *report=phrase_report();
    assert(report && strstr(report,"ready") && !strstr(report,"https://"));
    free(report);
    generating=false;
    phrase_file_t f;
    assert(phrase_file(&f,0,false,voice_config()));
    unsigned n=phrase_open(&f);
    expect_sd=true;
    left=0;
    assert(n==4800 && phrase_play(n) && played && requests==8);
    phrase_close();
}
