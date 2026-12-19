// Exercise the registered routes with the same HTTP/NVS doubles as MCP.
static char web_cookie[128], web_csrf[33], web_attempt[33];
static const char *web_origin="http://192.168.1.2:8080";
static const char *web_auth;
static char issued[65];

static void owner_response(httpd_req_t *r,const char *endpoint) {
    cJSON *j=cJSON_Parse(r->response);
    assert(j);
    const char *key=cJSON_GetStringValue(cJSON_GetObjectItem(j,"token"));
    if (key) { assert(mcp_token_valid(key)); strcpy(issued,key); }
    const char *id=cJSON_GetStringValue(cJSON_GetObjectItem(j,"attempt"));
    const char *csrf=cJSON_GetStringValue(cJSON_GetObjectItem(j,"csrf"));
    if (id) { assert(strlen(id)==32); strcpy(web_attempt,id); }
    if (csrf) { assert(strlen(csrf)==32); strcpy(web_csrf,csrf); }
    if (*r->set_cookie && strcmp(endpoint,"logout")) {
        assert(strstr(r->set_cookie,"; Path=/; HttpOnly; SameSite=Strict"));
        assert(!strstr(r->set_cookie,"Max-Age") && !strstr(r->set_cookie,"Expires"));
        *strchr(r->set_cookie,';')=0;
        assert(!strstr(r->response,r->set_cookie+sizeof OWNER_COOKIE-1));
        strcpy(web_cookie,r->set_cookie);
    }
    if (!strcmp(endpoint,"logout")) assert(strstr(r->set_cookie,"Max-Age=0"));
    cJSON_Delete(j);
}

static void owner_request(const char *endpoint,const char *body,int expected) {
    httpd_req_t r=make_request(body ? body : "");
    r.method=body ? HTTP_POST : HTTP_GET;
    set_header(&r,"Authorization",web_auth);
    set_header(&r,"Host","192.168.1.2:8080");
    set_header(&r,"Origin",web_origin);
    if (*web_attempt) set_header(&r,"X-Kubik-Attempt",web_attempt);
    if (*web_csrf) set_header(&r,"X-Kubik-CSRF",web_csrf);
    if (*web_cookie) set_header(&r,"Cookie",web_cookie);
    char path[80];
    snprintf(path,sizeof path,"/api/v1/owner/%s",endpoint);
    const httpd_uri_t *route=NULL;
    for (unsigned i=0;i<sizeof routes/sizeof *routes;i++)
        if (!strcmp(routes[i].uri,path) && routes[i].method==r.method) route=&routes[i];
    assert(route);
    route->handler(&r);
    assert(atoi(r.status)==expected && r.no_store);
    if (expected==200) owner_response(&r,endpoint);
    else assert(!*r.set_cookie);
    cJSON_Delete(r.headers);
}

static void confirm_attempt(void) {
    const char *first="{\"password\":\"first-test\"}";
    owner_request("login","{\"login\":\"admin\",\"password\":\"admin\"}",200);
    owner_request("password",first,403);
    uint32_t t=clock_us/1000;
    owner_pair_visible(334567);
    owner_pair_buttons(false,false,true,t); // release previous gesture
    owner_pair_buttons(false,false,true,t+10);
    owner_pair_buttons(false,false,true,t+500);
    owner_pair_buttons(false,true,true,t+600);
    owner_pair_buttons(false,true,true,t+1600);
    clock_us+=1600000;
}

static void bind_owner(void) {
    const char *first="{\"password\":\"first-test\"}";
    confirm_attempt();
    fail_commit=true;
    owner_request("password",first,500);
    fail_commit=false;
    assert(!*web_cookie && owner_state()==OWNER_STATE_MISSING);
    owner_request("password",first,403);
    clock_us+=5000000;
    confirm_attempt();
    char original=web_attempt[0];
    web_attempt[0]=original=='0' ? '1' : '0';
    owner_request("password",first,403);
    web_attempt[0]=original;
    owner_request("password","{\"password\":\"admin\"}",400);
    owner_request("password",first,200);
    assert(*web_cookie && *web_csrf && owner_state()==OWNER_STATE_OK);
    owner_request("phrases",NULL,200);
    owner_request("phrases","{\"action\":\"scan\"}",200);
    owner_request("phrases","{\"action\":\"start\",\"mask\":4096,\"confirm\":true}",400);
    owner_request("phrases","{\"action\":\"start\",\"mask\":1,\"confirm\":false}",400);
    char saved[128];
    strcpy(saved,web_cookie);
    web_cookie[0]=0;
    owner_request("password",first,401);
    strcpy(web_cookie,saved);
    web_attempt[0]=0;
}

#include "owner_access_test.h"

static void owner_sessions(void) {
    bind_owner();
    const char *change="{\"current\":\"first-test\",\"password\":\"second-test\"}";
    const char *login="{\"login\":\"admin\",\"password\":\"second-test\"}";
    char old[128],newer[128];
    strcpy(old,web_cookie);
    snprintf(web_cookie,sizeof web_cookie,"%.44s; %.44s",old,old);
    owner_request("session",NULL,401);
    snprintf(web_cookie,sizeof web_cookie,"theme=day; %.44s",old);
    owner_request("session",NULL,200);
    strcpy(web_cookie,old);
    web_auth="Bearer invalid";
    owner_request("session",NULL,403);
    web_auth=NULL;
    web_origin="http://foreign";
    owner_request("password",change,403);
    web_origin="http://192.168.1.2:8080";
    web_csrf[0]=web_csrf[0]=='0' ? '1' : '0';
    owner_request("password",change,403);
    web_csrf[0]=0;
    owner_request("phrases","{\"action\":\"scan\"}",403);
    owner_request("logout","",403);
    owner_request("session",NULL,200);
    httpd_req_t sub;
    open_stream(&sub,false);
    fail_commit=true;
    owner_request("password",change,500);
    finish_stream(&sub,true);
    open_stream(&sub,false);
    fail_commit=false;
    owner_request("password",change,200);
    finish_stream(&sub,false);
    assert(strcmp(old,web_cookie));
    strcpy(newer,web_cookie);
    strcpy(web_cookie,old);
    owner_request("session",NULL,401);
    strcpy(web_cookie,newer);
    owner_request("session",NULL,200);
    owner_request("logout","",200);
    owner_request("session",NULL,401);
    owner_request("login","{\"login\":\"admin\",\"password\":\"first-test\"}",401);
    owner_request("login",login,429);
    clock_us+=1000000;
    owner_request("login",login,200);
    strcpy(old,web_cookie);
    owner_request("login",login,200);
    assert(strcmp(old,web_cookie));
    clock_us+=OWNER_IDLE_US-1;
    owner_request("session","",200);
    clock_us+=OWNER_IDLE_US-1;
    owner_request("session",NULL,200);
    clock_us++;
    owner_request("session",NULL,401);
    owner_request("login",login,200);
    owner_stream_tests(login);
    owner_token_tests(login);
    connected=false;
    standalone_mcp_tick();
    connected=true;
    clock_us+=11000000;
    standalone_mcp_tick();
    owner_request("session",NULL,401);
    puts("Owner HTTP: binding, rotation, logout, CSRF, timeout and retry passed");
}
