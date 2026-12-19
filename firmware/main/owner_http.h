#pragma once
// Private handlers included after the bounded JSON reader. All mutable
// session data belongs to the single HTTP worker. Only GPIO can confirm.
#define OWNER_IDLE_US (1800LL * 1000000)
#define OWNER_COOKIE "kubik_owner="
#define OWNER_FLAGS "; Path=/; HttpOnly; SameSite=Strict"
static char pair_nonce[33];
static int pair_code;
static struct {
    char id[33], csrf[33];
    int64_t until;
} owner_session;
static int64_t owner_retry;
static unsigned owner_failures;

static bool owner_headers(httpd_req_t *req) {
    char host[32], origin[48], expected[48], auth[2];
    if (!atomic_load(&listening) ||
        httpd_req_get_hdr_value_str(req,"Authorization",auth,sizeof auth)!=ESP_ERR_NOT_FOUND ||
        httpd_req_get_hdr_value_str(req,"Host",host,sizeof host)!=ESP_OK) return false;
    snprintf(expected,sizeof expected,"http://%s",host);
    if (!device_origin(expected)) return false;
    esp_err_t found=httpd_req_get_hdr_value_str(req,"Origin",origin,sizeof origin);
    if (req->method==HTTP_GET && found==ESP_ERR_NOT_FOUND) return true;
    return found==ESP_OK && !strcmp(origin,expected);
}

static esp_err_t owner_reply(httpd_req_t *req,const char *body) {
    httpd_resp_set_type(req,"application/json");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    return httpd_resp_sendstr(req,body);
}

static void owner_random(char out[33]) {
    uint8_t bytes[16];
    esp_fill_random(bytes,sizeof bytes);
    for (unsigned i=0;i<sizeof bytes;i++) snprintf(out+2*i,3,"%02x",bytes[i]);
    mbedtls_platform_zeroize(bytes,sizeof bytes);
}

static bool owner_secret(httpd_req_t *req,const char *header,const char *expected) {
    char value[33];
    return httpd_req_get_hdr_value_str(req,header,value,sizeof value)==ESP_OK &&
        strlen(value)==32 && !mbedtls_ct_memcmp(value,expected,32);
}

// The SSE worker never reads cookies, CSRF or the HTTP task's 64-bit timer.
// Even generations belong to Bearer subscriptions, odd ones to browsers.
static atomic_uint owner_generation=1;
static atomic_uint owner_renewed_ms;

bool standalone_stream_allowed(unsigned generation) {
    if (!(generation&1u)) return standalone_mcp_listening() && generation==atomic_load(&agent_generation);
    unsigned renewed=atomic_load(&owner_renewed_ms);
    unsigned elapsed=(unsigned)(esp_timer_get_time()/1000)-renewed;
    return standalone_web_ready() && owner_state()==OWNER_STATE_OK && elapsed<OWNER_IDLE_US/1000 &&
        generation==atomic_load(&owner_generation);
}

static void owner_renew(void) {
    int64_t now=esp_timer_get_time();
    owner_session.until=now+OWNER_IDLE_US;
    atomic_store(&owner_renewed_ms,(unsigned)(now/1000));
}

static void owner_revoke(void) {
    atomic_fetch_add(&owner_generation,2);
    mbedtls_platform_zeroize(&owner_session,sizeof owner_session);
}

static bool owner_cookie_matches(httpd_req_t *req) {
    char cookies[384];
    if (esp_timer_get_time()>=owner_session.until || owner_state()!=OWNER_STATE_OK) {
        owner_revoke();
        return false;
    }
    if (httpd_req_get_hdr_value_str(req,"Cookie",cookies,sizeof cookies)!=ESP_OK) return false;
    const size_t prefix=sizeof OWNER_COOKIE-1;
    bool found=false;
    char *save=NULL;
    for (char *p=strtok_r(cookies,";",&save);p;p=strtok_r(NULL,";",&save)) {
        p+=strspn(p," \t");
        if (strncmp(p,OWNER_COOKIE,prefix)) continue;
        if (found || strlen(p+prefix)!=32 || mbedtls_ct_memcmp(p+prefix,owner_session.id,32)) return false;
        found=true;
    }
    return found;
}

static const char *owner_denial(httpd_req_t *req) {
    if (!owner_headers(req)) return "403 Forbidden";
    if (!owner_cookie_matches(req)) return "401 Unauthorized";
    if (req->method!=HTTP_GET && !owner_secret(req,"X-Kubik-CSRF",owner_session.csrf))
        return "403 Forbidden";
    return NULL;
}

static esp_err_t owner_session_reply(httpd_req_t *req) {
    char result[96];
    int64_t left=owner_session.until-esp_timer_get_time();
    if (left<=0) return status(req,"401 Unauthorized",true);
    snprintf(result,sizeof result,"{\"csrf\":\"%s\",\"idle_seconds\":%u,\"token_enabled\":%s}",
             owner_session.csrf,(unsigned)((left+999999)/1000000),enabled ? "true" : "false");
    return owner_reply(req,result);
}

static esp_err_t owner_issue(httpd_req_t *req) {
    char cookie[112];
    owner_revoke();
    owner_random(owner_session.id);
    owner_random(owner_session.csrf);
    owner_renew();
    snprintf(cookie,sizeof cookie,OWNER_COOKIE "%s" OWNER_FLAGS,owner_session.id);
    if (httpd_resp_set_hdr(req,"Set-Cookie",cookie)!=ESP_OK) {
        owner_revoke();
        return status(req,"500 Internal Server Error",true);
    }
    owner_failures=0;
    owner_retry=0;
    return owner_session_reply(req);
}

static esp_err_t owner_session_status(httpd_req_t *req) {
    const char *error=owner_denial(req);
    if (error) return status(req,error,true);
    if (req->content_len) return status(req,"400 Bad Request",true);
    // GET restores the page after reload. Only explicit user activity renews it.
    if (req->method==HTTP_POST) owner_renew();
    return owner_session_reply(req);
}

static esp_err_t owner_logout(httpd_req_t *req) {
    const char *error=owner_denial(req);
    if (error) return status(req,error,true);
    if (req->content_len) return status(req,"400 Bad Request",true);
    owner_revoke();
    httpd_resp_set_hdr(req,"Set-Cookie",OWNER_COOKIE "; Max-Age=0" OWNER_FLAGS);
    return owner_reply(req,"{}");
}

static esp_err_t owner_failed(httpd_req_t *req) {
    if (owner_failures<6) owner_failures++;
    owner_retry=esp_timer_get_time()+(1000000LL << (owner_failures-1));
    return status(req,"401 Unauthorized",true);
}

static void owner_dispose(cJSON *args) {
    for (cJSON *v=args->child;v;v=v->next)
        if (cJSON_IsString(v)) mbedtls_platform_zeroize(v->valuestring,strlen(v->valuestring));
    cJSON_Delete(args);
}

static esp_err_t owner_begin(httpd_req_t *req) {
    int code=100000+(int)(esp_random()%900000);
    if (!owner_pair_begin(code,esp_timer_get_time()/1000)) return status(req,"409 Conflict",true);
    owner_retry=esp_timer_get_time()+5000000;
    pair_code=code;
    owner_random(pair_nonce);
    char body[128];
    snprintf(body,sizeof body,"{\"code\":%d,\"attempt\":\"%s\",\"expires_in\":60}",code,pair_nonce);
    return owner_reply(req,body);
}

static bool check_login(cJSON *args,bool initial) {
    const char *name=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(args,"login"));
    const char *password=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(args,"password"));
    bool valid=cJSON_GetArraySize(args)==2 && name && password && !strcmp(name,"admin");
    esp_err_t check=ESP_ERR_INVALID_RESPONSE;
    if (valid && !initial) check=owner_check_password(password);
    bool ok=valid && (initial ? !strcmp(password,"admin") : check==ESP_OK);
    owner_dispose(args);
    if (valid && !ok && check==ESP_ERR_INVALID_RESPONSE) phrase_signal(PH_PASSWORD);
    return ok;
}

static esp_err_t owner_login(httpd_req_t *req) {
    if (!owner_headers(req)) return status(req,"403 Forbidden",true);
    if (esp_timer_get_time()<owner_retry) return status(req,"429 Too Many Requests",true);
    if (req->content_len>512) return status(req,"413 Payload Too Large",true);
    cJSON *args=rest_args(req);
    if (!args) return ESP_FAIL;
    bool initial=owner_state()==OWNER_STATE_MISSING;
    bool ok=check_login(args,initial);
    if (!ok) return owner_failed(req);
    return initial ? owner_begin(req) : owner_issue(req);
}

static esp_err_t owner_pair_status(httpd_req_t *req) {
    if (!owner_headers(req) || req->content_len) return status(req,"403 Forbidden",true);
    int current=owner_pair_current(esp_timer_get_time()/1000);
    if (!current || abs(current)!=pair_code || !owner_secret(req,"X-Kubik-Attempt",pair_nonce))
        return status(req,"404 Not Found",true);
    return owner_reply(req,current<0 ? "{\"confirmed\":true}" : "{\"confirmed\":false}");
}

static bool password_fields(const cJSON *args,const char *next,bool initial) {
    return next && strlen(next)>=8 && strlen(next)<=128 &&
        cJSON_GetArraySize(args)==(initial ? 1 : 2);
}

static esp_err_t owner_update(httpd_req_t *req,cJSON *args,bool initial) {
    const char *next=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(args,"password"));
    const char *old=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(args,"current"));
    if (!password_fields(args,next,initial))
        return status(req,"400 Bad Request",true);
    if (initial) {
        if (!owner_pair_take(pair_code,esp_timer_get_time()/1000)) return status(req,"403 Forbidden",true);
        mbedtls_platform_zeroize(pair_nonce,sizeof pair_nonce);
        pair_code=0;
    } else {
        if (esp_timer_get_time()<owner_retry) return status(req,"429 Too Many Requests",true);
        if (!old) return owner_failed(req);
        if (!strcmp(old,next)) return status(req,"400 Bad Request",true);
    }
    esp_err_t err=owner_change_password(initial ? NULL : old,next);
    if (err==ESP_ERR_INVALID_RESPONSE || err==ESP_ERR_INVALID_ARG) return owner_failed(req);
    if (err!=ESP_OK) return status(req,"500 Internal Server Error",true);
    return owner_issue(req);
}

static esp_err_t owner_password(httpd_req_t *req) {
    bool initial=owner_state()==OWNER_STATE_MISSING;
    if (initial) {
        if (!owner_headers(req) || !owner_secret(req,"X-Kubik-Attempt",pair_nonce))
            return status(req,"403 Forbidden",true);
    } else {
        const char *error=owner_denial(req);
        if (error) return status(req,error,true);
    }
    if (req->content_len>512) return status(req,"413 Payload Too Large",true);
    cJSON *args=rest_args(req);
    if (!args) return ESP_FAIL;
    esp_err_t result=owner_update(req,args,initial);
    owner_dispose(args);
    return result;
}

static esp_err_t issue_agent_token(const char *password,bool replace,char value[65]) {
    uint8_t digest[32];
    owner_random(value);
    owner_random(value+32);
    if (!vault_digest(value,digest) || (enabled && !mbedtls_ct_memcmp(agent_digest,digest,32)))
        return ESP_FAIL;
    esp_err_t err=owner_token_store(password,value,replace);
    if (err==ESP_OK) {
        atomic_fetch_add(&agent_generation,2);
        memcpy(agent_digest,digest,sizeof digest);
        enabled=true;
    }
    return err;
}

static esp_err_t token_operation(cJSON *args,char value[65]) {
    const char *action=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(args,"action"));
    const char *password=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(args,"password"));
    if (!action || !password || !*password || strlen(password)>128) return ESP_ERR_INVALID_ARG;
    bool replace=!strcmp(action,"regenerate");
    if (cJSON_GetArraySize(args)!=(replace ? 3 : 2)) return ESP_ERR_INVALID_ARG;
    if (replace && !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(args,"confirm"))) return ESP_ERR_INVALID_ARG;
    if (!strcmp(action,"reveal")) return owner_token_read(password,value);
    if (!replace && strcmp(action,"generate")) return ESP_ERR_INVALID_ARG;
    return issue_agent_token(password,replace,value);
}

static esp_err_t owner_token(httpd_req_t *req) {
    const char *error=owner_denial(req);
    if (error) return status(req,error,true);
    if (esp_timer_get_time()<owner_retry) return status(req,"429 Too Many Requests",true);
    if (req->content_len>512) return status(req,"413 Payload Too Large",true);
    cJSON *args=rest_args(req);
    if (!args) return ESP_FAIL;
    char value[65]={0}, body[96];
    esp_err_t err=token_operation(args,value);
    owner_dispose(args);
    if (!err) snprintf(body,sizeof body,"{\"token\":\"%s\"}",value);
    mbedtls_platform_zeroize(value,sizeof value);
    if (err==ESP_ERR_INVALID_RESPONSE) return owner_failed(req);
    if (err==ESP_ERR_INVALID_ARG) return status(req,"400 Bad Request",true);
    if (err==ESP_ERR_INVALID_STATE) return status(req,"409 Conflict",true);
    if (err!=ESP_OK) return status(req,"500 Internal Server Error",true);
    owner_failures=0;
    owner_renew();
    esp_err_t result=owner_reply(req,body);
    mbedtls_platform_zeroize(body,sizeof body);
    return result;
}

static int start_selected(cJSON *j,const char *action,int count) {
    bool force=!strcmp(action,"rebuild");
    if (!force && strcmp(action,"start")) return 400;
    cJSON *mask=cJSON_GetObjectItemCaseSensitive(j,"mask");
    if (count!=3 || !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j,"confirm")) ||
        !cJSON_IsNumber(mask) || mask->valuedouble!=mask->valueint ||
        mask->valueint<1 || mask->valueint>PH_ALL) return 400;
    return phrase_start(mask->valueint,false,force) ? 200 : 409;
}

static int diagnostic_action(cJSON *j,const char *action,int count) {
    if (count!=2) return 400;
    if (!strcmp(action,"wifi_loss")) {
        if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j,"confirm"))) return 400;
        return phrase_diagnostic(PH_COUNT) ? 200 : 409;
    }
    cJSON *slot=cJSON_GetObjectItemCaseSensitive(j,"slot");
    if (!cJSON_IsNumber(slot) || slot->valuedouble!=slot->valueint ||
        slot->valueint<0 || slot->valueint>=PH_COUNT) return 400;
    return phrase_diagnostic(slot->valueint) ? 200 : 409;
}

static int auth_audio_setting(cJSON *j,int count) {
    cJSON *audio=cJSON_GetObjectItemCaseSensitive(j,"enabled");
    if (count!=2 || !cJSON_IsBool(audio)) return 400;
    return phrase_set_auth_audio(cJSON_IsTrue(audio)) ? 200 : 500;
}

static int phrase_action(cJSON *j) {
    const char *action=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j,"action"));
    if (!action) return 400;
    int count=cJSON_GetArraySize(j);
    if (!strcmp(action,"play") || !strcmp(action,"wifi_loss")) return diagnostic_action(j,action,count);
    if (!strcmp(action,"reply_cache")) return reply_setting(j);
    if (!strcmp(action,"auth_audio")) return auth_audio_setting(j,count);
    if (!strcmp(action,"stop") && count==1) { phrase_stop(); return 200; }
    if (!strcmp(action,"scan") && count==1) return phrase_start(PH_ALL,true,false) ? 200 : 409;
    return start_selected(j,action,count);
}

static esp_err_t owner_phrases(httpd_req_t *req) {
    const char *error=owner_denial(req);
    if (error) return status(req,error,true);
    if (req->method==HTTP_POST) {
        cJSON *args=rest_args(req);
        if (!args) return ESP_FAIL;
        int code=phrase_action(args);
        cJSON_Delete(args);
        if (code==500) return status(req,"500 Internal Server Error",true);
        if (code!=200) return status(req,code==409?"409 Conflict":"400 Bad Request",true);
    }
    char *body=phrase_report();
    if (!body) return status(req,"500 Internal Server Error",true);
    esp_err_t result=owner_reply(req,body);
    free(body);
    return result;
}
