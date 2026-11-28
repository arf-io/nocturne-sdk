#include <nocturne/json.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"json consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)

static NtResult parse(const char *text, NtJson **out, NtJsonError *error)
{
    return nt_json_parse(NULL,(NtByteView){text,strlen(text)},NULL,out,error);
}

static void reject(const char *text, const char *message)
{
    NtJson *json = NULL;
    NtJsonError error;
    const NtResult result = parse(text,&json,&error);
    if (result == NT_RESULT_OK || json || (message && strcmp(error.message,message))) {
        fprintf(stderr,"expected rejection of %s with '%s', got %d '%s'\n",text,message ? message : "",
                (int)result,error.message);
        exit(EXIT_FAILURE);
    }
}

static void reject_bytes(const char *text, size_t count)
{
    NtJson *json = NULL;
    CHECK(nt_json_parse(NULL,(NtByteView){text,count},NULL,&json,NULL) != NT_RESULT_OK && !json);
}

static uint64_t bits_of(double v) { uint64_t b; memcpy(&b,&v,sizeof b); return b; }

static void decimal(const char *text, uint64_t expected)
{
    double v;
    CHECK(nt_json_decimal((NtByteView){text,strlen(text)},&v) == NT_RESULT_OK);
    if (bits_of(v) != expected) {
        fprintf(stderr,"%s: expected %016llx got %016llx\n",text,(unsigned long long)expected,(unsigned long long)bits_of(v));
        exit(EXIT_FAILURE);
    }
}

static void format(double v, const char *expected)
{
    char text[1100];
    size_t n;
    CHECK(nt_json_number_format(v,text,sizeof text,&n) == NT_RESULT_OK);
    if (strcmp(text,expected) || n != strlen(expected)) {
        fprintf(stderr,"format: expected %s got %s\n",expected,text);
        exit(EXIT_FAILURE);
    }
}

static uint64_t state = 0x9e3779b97f4a7c15ull;
static uint64_t next(void) { state ^= state << 13; state ^= state >> 7; state ^= state << 17; return state; }

int main(void)
{
    NtJson *json = NULL;
    NtJsonError error;
    const char *doc = "{\"op\":\"set\",\"path\":\"/a\\u00e9\",\"list\":[1,2.5,{\"k\":null}],\"t\":true}";
    CHECK(parse(doc,&json,&error) == NT_RESULT_OK);
    CHECK(nt_json_token(json,0)->type == NT_JSON_OBJECT && nt_json_token(json,0)->count == 4);
    const uint32_t list = nt_json_field(json,0,"list");
    CHECK(list != NT_JSON_NONE && nt_json_token(json,list)->count == 3);
    uint32_t item = nt_json_first(json,list);
    CHECK(nt_json_token(json,item)->number == 1);
    item = nt_json_after(json,list,item);
    CHECK(nt_json_token(json,item)->number == 2.5);
    item = nt_json_after(json,list,item);
    CHECK(nt_json_token(json,item)->type == NT_JSON_OBJECT);
    CHECK(nt_json_after(json,list,item) == NT_JSON_NONE);
    char text[16];
    size_t length;
    CHECK(nt_json_string(json,nt_json_field(json,0,"path"),text,sizeof text,&length) == NT_RESULT_OK);
    CHECK(length == 4 && !strcmp(text,"/a\xc3\xa9"));
    CHECK(nt_json_string(json,nt_json_field(json,0,"path"),text,4,NULL) == NT_RESULT_INSUFFICIENT_BUFFER);
    CHECK(nt_json_string_equal(json,nt_json_field(json,0,"op"),"set"));
    CHECK(nt_json_field(json,0,"missing") == NT_JSON_NONE && nt_json_field(json,list,"op") == NT_JSON_NONE);
    NtByteView span = nt_json_span(json,list);
    CHECK(span.count == 18 && !memcmp(span.data,"[1,2.5,{\"k\":null}]",18));
    nt_json_destroy(json);

    /* Deep equality ignores member order and escaping, but not type. */
    NtJson *a = NULL, *b = NULL;
    CHECK(parse("{\"x\":[1,\"\\u0041\"],\"y\":{\"z\":false}}",&a,NULL) == NT_RESULT_OK);
    CHECK(parse("{\"y\":{\"z\":false},\"x\":[1.0,\"A\"]}",&b,NULL) == NT_RESULT_OK);
    CHECK(nt_json_equal(a,0,b,0));
    nt_json_destroy(b);
    CHECK(parse("{\"y\":{\"z\":0},\"x\":[1,\"A\"]}",&b,NULL) == NT_RESULT_OK);
    CHECK(!nt_json_equal(a,0,b,0));
    nt_json_destroy(a);
    nt_json_destroy(b);

    /* Hostile and malformed input. */
    reject("","Missing JSON value");
    reject("{\"a\":1,}","Invalid number");
    reject("{\"a\":1,\"a\":2}","Duplicate object key");
    reject("{\"a\":1,\"\\u0061\":2}","Duplicate object key");
    reject("{1:2}","Object key must be string");
    reject("{\"a\" 1}","Missing colon");
    reject("[1 2]","Missing comma");
    reject("[1,2","Unclosed container");
    reject("\"abc","Unclosed string");
    reject("\"\\ud800\"","Invalid Unicode or JSON escape");
    reject("\"\\udc00\"","Invalid Unicode or JSON escape");
    reject("\"\\ud800\\u0041\"","Invalid Unicode or JSON escape");
    reject("\"\xc0\xaf\"","Invalid Unicode or JSON escape");
    reject("\"\xed\xa0\x80\"","Invalid Unicode or JSON escape");
    reject("\"\xf4\x90\x80\x80\"","Invalid Unicode or JSON escape");
    reject("\"a\tb\"","Invalid Unicode or JSON escape");
    reject("\"\\x\"","Invalid Unicode or JSON escape");
    reject("01","Unexpected text after JSON value");
    reject("1.","Invalid decimal");
    reject("1e","Invalid exponent");
    reject("1e+","Invalid exponent");
    reject("-","Invalid number");
    reject("+1","Invalid number");
    reject(".5","Invalid number");
    reject("nul","Invalid literal");
    reject("truex","Unexpected text after JSON value");
    reject("[1] [2]","Unexpected text after JSON value");
    reject("1e400","Nonfinite number or numeric range");
    reject("-1e101","Nonfinite number or numeric range");
    reject("1.000000000000001e100","Nonfinite number or numeric range");
    reject("NaN","Invalid number");
    reject_bytes("[1]\0",4);
    reject_bytes("\"a\0b\"",5);
    /* Depth: 24 values deep pass, 25 fail. */
    char deep[64];
    memset(deep,'[',23); deep[23] = '1'; memset(deep + 24,']',23); deep[47] = 0;
    CHECK(parse(deep,&json,NULL) == NT_RESULT_OK);
    nt_json_destroy(json);
    memset(deep,'[',24); deep[24] = '1'; memset(deep + 25,']',24); deep[49] = 0;
    reject(deep,"JSON depth/token capacity");
    /* Token and byte limits. */
    const NtJsonLimits tight = {.bytes=64,.tokens=4,.depth=0};
    CHECK(nt_json_parse(NULL,(NtByteView){"[1,2,3]",7},&tight,&json,NULL) == NT_RESULT_OK);
    nt_json_destroy(json);
    CHECK(nt_json_parse(NULL,(NtByteView){"[1,2,3,4]",9},&tight,&json,&error) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(!strcmp(error.message,"JSON depth/token capacity") && error.offset == 7);
    CHECK(nt_json_parse(NULL,(NtByteView){"[1,2,3,4]",9},&(NtJsonLimits){.bytes=8,.tokens=0,.depth=0},&json,&error) == NT_RESULT_OUT_OF_RANGE);
    /* A large document of distinct keys stays linear enough and is accepted. */
    {
        const size_t keys = 4000;
        char *big = malloc(keys * 16 + 8);
        size_t at = 0;
        big[at++] = '{';
        for (size_t i = 0; i < keys; i++) at += (size_t)snprintf(big + at,keys * 16 + 8 - at,"%s\"k%zu\":%zu",i ? "," : "",i,i);
        big[at++] = '}';
        CHECK(nt_json_parse(NULL,(NtByteView){big,at},NULL,&json,NULL) == NT_RESULT_OK);
        CHECK(nt_json_token(json,nt_json_field(json,0,"k3999"))->number == 3999);
        nt_json_destroy(json);
        free(big);
    }
    /* Error offsets point at the failing byte. */
    CHECK(parse("[1, tru]",&json,&error) != NT_RESULT_OK && error.offset == 4);

    /* Exact decimal conversion. */
    decimal("0.1",0x3fb999999999999aull);
    decimal("2.2250738585072011e-308",0x000fffffffffffffull);
    decimal("2.2250738585072012e-308",0x0010000000000000ull);
    decimal("9007199254740993",0x4340000000000000ull);
    decimal("9007199254740995",0x4340000000000002ull);
    decimal("4.9406564584124654e-324",1);
    decimal("2.4703282292062327e-324",0);
    decimal("2.4703282292062328e-324",1);
    decimal("1e-400",0);
    decimal("-1e-400",0x8000000000000000ull);
    decimal("-0",0x8000000000000000ull);
    decimal("1e100",0x54b249ad2594c37dull);
    decimal("0.000000000000000000000000000000000000000000000000000000000000000001",0x323af5bf109550f2ull);
    {
        /* 9007199254740993 followed by 800 zeros and a final one rounds up (sticky). */
        char digits[1000] = "9007199254740993.";
        size_t n = strlen(digits);
        memset(digits + n,'0',800); digits[n + 800] = '1'; digits[n + 801] = 0;
        decimal(digits,0x4340000000000001ull);
        digits[n + 800] = '0';
        decimal(digits,0x4340000000000000ull);
    }
    format(0,"0");
    format(-0.0,"-0.0");
    format(1,"1");
    format(-42,"-42");
    format(0.5,"0.5");
    format(0.1,"0.1000000000000000055511151231257827021181583404541015625");
    format(1e21,"1000000000000000000000");
    {
        char tiny[1100];
        size_t n;
        CHECK(nt_json_number_format(5e-324,tiny,sizeof tiny,&n) == NT_RESULT_OK && n == 1076 && strlen(tiny) == n);
        CHECK(!memcmp(tiny,"0.",2) && strspn(tiny + 2,"0") == 323 && !memcmp(tiny + 325,"4940656458",10));
        CHECK(!strcmp(tiny + n - 9,"447265625"));
    }
    CHECK(nt_json_number_format(1e101,text,sizeof text,NULL) == NT_RESULT_OUT_OF_RANGE);
    CHECK(nt_json_number_format(0.1,text,8,NULL) == NT_RESULT_INSUFFICIENT_BUFFER);
    /* Every formatted finite value reads back to the same bits. */
    for (int i = 0; i < 20000; i++) {
        uint64_t bits = next();
        double v;
        memcpy(&v,&bits,sizeof v);
        if (!(v >= -1e100 && v <= 1e100)) continue;
        char out[1100];
        size_t n;
        CHECK(nt_json_number_format(v,out,sizeof out,&n) == NT_RESULT_OK);
        double back;
        CHECK(nt_json_decimal((NtByteView){out,n},&back) == NT_RESULT_OK && bits_of(back) == bits);
    }

    /* Writer: commas, escapes, nesting and sticky failure. */
    NtJsonWriter *w = NULL;
    CHECK(nt_json_writer_create(NULL,0,&w) == NT_RESULT_OK);
    nt_json_write_begin(w,'{');
    nt_json_write_key(w,"a"); nt_json_write_number(w,0.5);
    nt_json_write_key(w,"b\"q"); nt_json_write_begin(w,'[');
    nt_json_write_integer(w,-3); nt_json_write_bool(w,true); nt_json_write_null(w);
    nt_json_write_text(w,"x\n\x01\xc3\xa9");
    nt_json_write_end(w);
    nt_json_write_key(w,"c"); nt_json_write_raw(w,(NtByteView){"{\"z\":1}",7});
    nt_json_write_end(w);
    CHECK(nt_json_writer_status(w) == NT_RESULT_OK);
    const NtByteView view = nt_json_writer_view(w);
    const char *expected = "{\"a\":0.5,\"b\\\"q\":[-3,true,null,\"x\\n\\u0001\xc3\xa9\"],\"c\":{\"z\":1}}";
    CHECK(view.count == strlen(expected) && !memcmp(view.data,expected,view.count));
    CHECK(parse(view.data,&json,NULL) == NT_RESULT_OK);
    nt_json_destroy(json);
    nt_json_writer_reset(w);
    CHECK(nt_json_write_text(w,"\xff") == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_json_write_integer(w,1) == NT_RESULT_INVALID_ARGUMENT);
    nt_json_writer_destroy(w);
    CHECK(nt_json_writer_create(NULL,8,&w) == NT_RESULT_OK);
    CHECK(nt_json_write_text(w,"123456789") == NT_RESULT_OUT_OF_RANGE);
    nt_json_writer_destroy(w);
    puts("json ok");
    return 0;
}
