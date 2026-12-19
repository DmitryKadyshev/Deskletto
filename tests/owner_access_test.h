// Registered routes only. Every request runs its production handler.
static httpd_req_t browser_request(int method,const char *body) {
    httpd_req_t r=make_request(body);
    r.method=method;
    r.handle=server;
    set_header(&r,"Authorization",NULL);
    set_header(&r,"Cookie",web_cookie);
    set_header(&r,"Host","192.168.1.2:8080");
    set_header(&r,"Origin",web_origin);
    if (method==HTTP_POST) set_header(&r,"X-Kubik-CSRF",web_csrf);
    return r;
}

static void denied_route(const httpd_uri_t *route,const char *header,const char *value,int code) {
    httpd_req_t r=browser_request(route->method,"{}");
    r.user_ctx=route->user_ctx;
    set_header(&r,header,value);
    unsigned calls=tool_calls, boots=restarts;
    route->handler(&r);
    assert(atoi(r.status)==code && !r.offset && r.no_store && r.closed);
    assert(tool_calls==calls && restarts==boots);
    cJSON_Delete(r.headers);
}

static void allowed_route(const httpd_uri_t *route) {
    if (route->handler==subscribe) return;
    httpd_req_t r=browser_request(route->method,route->method==HTTP_POST?"{}":"");
    r.user_ctx=route->user_ctx;
    route->handler(&r);
    int code=atoi(r.status);
    assert((code==200 || code==400 || code==409) && r.no_store);
    if (route->method==HTTP_POST) assert(r.offset==2);
    if (route->handler==voice_settings && route->method==HTTP_GET)
        assert(code==200 && strstr(r.response,"configured"));
    cJSON_Delete(r.headers);
}

static void owner_route_matrix(void) {
    for (size_t i=0;i<sizeof routes/sizeof *routes;i++) {
        const httpd_uri_t *route=&routes[i];
        if (route->handler==dashboard) continue;
        if (!strcmp(route->uri,"/mcp")) {
            denied_route(route,"Origin",NULL,401);
            continue;
        }
        if (!strncmp(route->uri,"/api/v1/owner/",14)) {
            char bearer[80];
            snprintf(bearer,sizeof bearer,"Bearer %s",token);
            denied_route(route,"Authorization",bearer,403);
            continue;
        }
        denied_route(route,"Cookie",NULL,401);
        denied_route(route,"Authorization","Bearer bad",401);
        denied_route(route,"Authorization","",401);
        denied_route(route,"Authorization",
            "Bearer aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",401);
        denied_route(route,"Origin","http://foreign",403);
        denied_route(route,"Host","wrong-host",403);
        if (route->method==HTTP_POST) {
            denied_route(route,"X-Kubik-CSRF",NULL,403);
            denied_route(route,"Origin",NULL,403);
        }
        allowed_route(route);
    }
}

static void open_stream(httpd_req_t *req,bool agent) {
    *req=browser_request(HTTP_GET,"");
    if (agent) {
        char auth[80];
        snprintf(auth,sizeof auth,"Bearer %s",token);
        set_header(req,"Authorization",auth);
    }
    assert(subscribe(req)==ESP_OK && push_active() && pending_stream);
    assert((!(subscriber_generation&1u))==agent);
    push_event("voice_input",7);
}

static void finish_stream(httpd_req_t *req,bool delivered) {
    pending_stream(stream_request);
    assert(!pending_stream && !push_active() && pool_closed);
    assert((strstr(req->response,"private-test-payload")!=NULL)==delivered);
    cJSON_Delete(req->headers);
}

static void usb_access_test(const char *login) {
    // Restore the token erased by the lifecycle test, then disable through USB.
    assert(owner_token_usb(token)==ESP_OK);
    cJSON *disable=cJSON_Parse("{\"enabled\":false}");
    char reply[128];
    standalone_mcp_config(disable,reply,sizeof reply);
    cJSON_Delete(disable);
    assert(!saved_token[0] && strstr(reply,"reboot_required"));
    connected=false;
    standalone_mcp_tick();
    standalone_mcp_load();
    connected=true;
    clock_us+=11000000;
    standalone_mcp_tick();
    assert(!enabled && standalone_web_ready() && !standalone_mcp_listening());
    httpd_req_t r=make_request("");
    set_header(&r,"Authorization",NULL);
    r.method=HTTP_GET;
    assert(dashboard(&r)==ESP_OK && strstr(r.response,"Device settings"));
    cJSON_Delete(r.headers);
    r=make_request("");
    other(&r);
    assert(atoi(r.status)==401); // formerly valid token
    cJSON_Delete(r.headers);
    owner_request("login","{\"login\":\"admin\",\"password\":\"admin\"}",401);
    clock_us+=1000000;
    owner_request("login",login,200);
}

static void owner_stream_tests(const char *login) {
    httpd_req_t req;
    usb_access_test(login);
    owner_route_matrix();
    req=browser_request(HTTP_POST,"{\"volume\":40}");
    req.user_ctx="kubik_settings";
    unsigned before=tool_calls;
    assert(rest(&req)==ESP_OK && atoi(req.status)==200 && tool_calls==before+1);
    cJSON_Delete(req.headers);
    open_stream(&req,false);
    clock_us+=OWNER_IDLE_US-2000;
    owner_request("session","",200);
    clock_us+=5000;
    finish_stream(&req,true);
    open_stream(&req,false);
    clock_us+=OWNER_IDLE_US;
    finish_stream(&req,false);
    owner_request("login",login,200);
    open_stream(&req,false);
    owner_request("login",login,200);
    finish_stream(&req,false);
    open_stream(&req,false);
    owner_request("logout","",200);
    finish_stream(&req,false);
    assert(owner_token_usb(token)==ESP_OK);
    standalone_mcp_load();
    assert(enabled);
    owner_request("login",login,200);
    owner_route_matrix();
    open_stream(&req,true);
    httpd_req_t busy=browser_request(HTTP_GET,"");
    subscribe(&busy);
    assert(atoi(busy.status)==503 && busy.no_store && !(subscriber_generation&1u));
    cJSON_Delete(busy.headers);
    owner_request("logout","",200);
    finish_stream(&req,true);
    owner_request("login",login,200);
    open_stream(&req,false);
    revoke_before_payload=true;
    finish_stream(&req,false);
    revoke_before_payload=false;
    owner_request("login",login,200);
    puts("Owner REST access matrix and SSE revocation passed");
}

static void check_agent_key(const char *candidate,bool expected) {
    httpd_req_t r=make_request("");
    char auth[80];
    snprintf(auth,sizeof auth,"Bearer %s",candidate);
    set_header(&r,"Authorization",auth);
    other(&r);
    assert(atoi(r.status)==(expected?405:401));
    cJSON_Delete(r.headers);
}

static void owner_token_tests(const char *login) {
    const char *generate="{\"action\":\"generate\",\"password\":\"second-test\"}";
    const char *rotate="{\"action\":\"regenerate\",\"confirm\":true,\"password\":\"second-test\"}";
    const char *show="{\"action\":\"reveal\",\"password\":\"second-test\"}";
    httpd_req_t sub;
    assert(owner_token_usb(NULL)==ESP_OK);
    standalone_mcp_load();
    assert(!enabled);
    owner_request("token",show,409);
    owner_request("token",generate,200);
    char first[65];
    strcpy(first,issued);
    assert(enabled && mcp_token_valid(first));
    char wrong[65];
    strcpy(wrong,first);
    wrong[0]=wrong[0]=='b'?'a':'b';
    check_agent_key(wrong,false);
    owner_request("token",generate,409);
    owner_request("token","{\"action\":\"regenerate\",\"password\":\"second-test\"}",400);
    owner_request("token","{\"action\":\"reveal\",\"password\":\"wrong\"}",401);
    owner_request("token",show,429);
    clock_us+=1000000;
    issued[0]=0;
    owner_request("token",show,200);
    assert(!strcmp(first,issued));
    strcpy(token,first);
    open_stream(&sub,true);
    fail_commit=true;
    owner_request("token",rotate,500);
    fail_commit=false;
    finish_stream(&sub,true);
    check_agent_key(first,true);
    open_stream(&sub,true);
    owner_request("token",rotate,200);
    finish_stream(&sub,false);
    assert(strcmp(first,issued));
    check_agent_key(first,false);
    strcpy(token,issued);
    check_agent_key(token,true);
    owner_request("logout","",200);
    owner_request("token",show,401);
    memset(agent_digest,0,sizeof agent_digest);
    standalone_mcp_load();
    check_agent_key(first,false);
    check_agent_key(token,true);
    owner_request("login",login,200);
    issued[0]=0;
    owner_request("token",show,200);
    assert(!strcmp(issued,token));
    assert(!*saved_token);
    puts("Token issuance, failed write, rotation, SSE, restart and reveal passed");
}
