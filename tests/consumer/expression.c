#include <nocturne/expression.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"expression consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)

static NtStore *store;
static NtJsonWriter *out;

static NtJson *doc(const char *text)
{
    NtJson *json = NULL;
    if (nt_json_parse(NULL,(NtByteView){text,strlen(text)},NULL,&json,NULL)) {
        fprintf(stderr,"bad test JSON %s\n",text);
        exit(EXIT_FAILURE);
    }
    return json;
}

/* Evaluate under a language; NULL expected means compile or evaluation fails. */
static void expect(NtExpressionLanguage language, const char *source, const char *expected,
                   const NtExpressionIntent *intent, const NtExpressionHost *host)
{
    NtJson *json = doc(source);
    NtExpression *e = NULL;
    NtResult r = nt_expression_compile(NULL,store,language,json,0,host,&e);
    nt_json_writer_reset(out);
    if (!r) r = nt_expression_evaluate(e,store,intent,host,out);
    const NtByteView v = nt_json_writer_view(out);
    const bool ok = expected ? r == NT_RESULT_OK && v.count == strlen(expected) && !memcmp(v.data,expected,v.count) : r != NT_RESULT_OK;
    if (!ok) {
        fprintf(stderr,"%s %s: expected %s, got %d %.*s\n",language ? "data" : "numeric",source,
                expected ? expected : "failure",(int)r,(int)v.count,v.data);
        exit(EXIT_FAILURE);
    }
    nt_expression_destroy(e);
    nt_json_destroy(json);
}
#define NUM(s, e) expect(NT_EXPRESSION_NUMERIC,s,e,NULL,NULL)
#define DATA(s, e) expect(NT_EXPRESSION_DATA,s,e,NULL,NULL)

static NtResult host_compile(void *context, const NtJson *json, uint32_t token, bool *claimed, bool *numeric,
                             uint64_t *reference)
{
    (void)context;
    const uint32_t clock = nt_json_field(json,token,"clock");
    if (clock != NT_JSON_NONE) { *claimed = true; *numeric = true; *reference = 1; return NT_RESULT_OK; }
    const uint32_t name = nt_json_field(json,token,"name");
    if (name != NT_JSON_NONE) { *claimed = true; *numeric = false; *reference = 2; return NT_RESULT_OK; }
    return NT_RESULT_OK;
}

static NtResult host_evaluate(void *context, const NtJson *json, uint32_t token, uint64_t reference, NtJsonWriter *w)
{
    (void)context;
    if (reference == 2 && nt_json_field(json,token,"name") == NT_JSON_NONE) return NT_RESULT_INVALID_ARGUMENT;
    return reference == 1 ? nt_json_write_number(w,1500) : nt_json_write_text(w,"lamp");
}

int main(void)
{
    CHECK(nt_store_create(NULL,&store) == NT_RESULT_OK);
    CHECK(nt_json_writer_create(NULL,0,&out) == NT_RESULT_OK);
    uint32_t a, b, flag, name, data;
    CHECK(nt_store_define(store,"/a",NT_DATA_NUMBER,(NtByteView){"2",1},&a) == NT_RESULT_OK && a == 0);
    CHECK(nt_store_define(store,"/b",NT_DATA_NUMBER,(NtByteView){0},&b) == NT_RESULT_OK && b == 1);
    CHECK(nt_store_define(store,"/a",NT_DATA_NUMBER,(NtByteView){0},NULL) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_store_define(store,"rel",NT_DATA_NUMBER,(NtByteView){0},NULL) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_store_define(store,"/big",NT_DATA_NUMBER,(NtByteView){"1e13",4},NULL) == NT_RESULT_OUT_OF_RANGE);
    CHECK(nt_store_define(store,"/flag",NT_DATA_BOOLEAN,(NtByteView){"true",4},&flag) == NT_RESULT_OK);
    CHECK(nt_store_define(store,"/name",NT_DATA_STRING,(NtByteView){"\"Lu\\u0063\"",10},&name) == NT_RESULT_OK);
    CHECK(nt_store_define(store,"/bad",NT_DATA_STRING,(NtByteView){"3",1},NULL) == NT_RESULT_INVALID_ARGUMENT);
    const char *payload = "{\"list\":[10,20,{\"k~/\":5}],\"s\":\"x\"}";
    CHECK(nt_store_define(store,"/data",NT_DATA_JSON,(NtByteView){payload,strlen(payload)},&data) == NT_RESULT_OK);
    CHECK(nt_store_define(store,"/deep",NT_DATA_JSON,(NtByteView){"[[[[[[[[1]]]]]]]]",17},NULL) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_store_set_number(store,b,1e12) == NT_RESULT_OK && nt_store_set_number(store,b,1.5e12) == NT_RESULT_OUT_OF_RANGE);
    CHECK(nt_store_set_number(store,flag,1) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_store_set_number(store,b,-3) == NT_RESULT_OK);

    /* Numeric language: every operator and its failure modes. */
    NUM("3","3");
    NUM("1e13",NULL);
    NUM("{\"add\":[1,2,3.5]}","6.5");
    NUM("{\"add\":[1]}",NULL);
    NUM("{\"subtract\":[{\"path\":\"/a\"},5]}","-3");
    NUM("{\"subtract\":[1,2,3]}",NULL);
    NUM("{\"multiply\":[{\"path\":\"/b\"},{\"path\":\"/a\"},2]}","-12");
    NUM("{\"divide\":[1,0]}",NULL);
    NUM("{\"divide\":[1,4]}","0.25");
    NUM("{\"min\":[4,-2,9]}","-2");
    NUM("{\"max\":[4,-2,9]}","9");
    NUM("{\"negate\":4}","-4");
    NUM("{\"abs\":{\"negate\":0}}","0");
    NUM("{\"abs\":-7}","7");
    NUM("{\"clamp\":{\"value\":5,\"min\":0,\"max\":2}}","2");
    NUM("{\"clamp\":{\"value\":5,\"min\":3,\"max\":2}}",NULL);
    NUM("{\"floor\":-0.5}","-1");
    NUM("{\"ceil\":-0.5}","-0.0");
    NUM("{\"round\":-2.5}","-2");
    NUM("{\"round\":2.5}","3");
    NUM("{\"lerp\":{\"from\":2,\"to\":4,\"amount\":0.25}}","2.5");
    NUM("{\"remap\":{\"value\":5,\"inMin\":0,\"inMax\":10,\"outMin\":100,\"outMax\":200}}","150");
    NUM("{\"remap\":{\"value\":5,\"inMin\":1,\"inMax\":1,\"outMin\":0,\"outMax\":1}}",NULL);
    NUM("{\"convert\":{\"value\":212,\"from\":\"fahrenheit\",\"to\":\"celsius\"}}","100.00000000000005684341886080801486968994140625");
    NUM("{\"convert\":{\"value\":1,\"from\":\"meters\",\"to\":\"seconds\"}}",NULL);
    NUM("{\"multiply\":[1000000,1000000,2]}",NULL);
    NUM("{\"path\":\"/flag\"}",NULL);
    NUM("{\"path\":\"/missing\"}",NULL);
    NUM("{\"add\":[1,2],\"extra\":1}",NULL);
    NUM("{\"intentField\":\"value\"}",NULL);
    NUM("\"text\"",NULL);

    /* Data language. */
    DATA("\"text\"","\"text\"");
    DATA("[1]",NULL);
    DATA("{\"literal\":[1,{\"a\":2}]}","[1,{\"a\":2}]");
    DATA("{\"path\":\"/name\"}","\"Lu\\u0063\"");
    DATA("{\"path\":\"/data\",\"pointer\":\"/list/2/k~0~1\"}","5");
    DATA("{\"path\":\"/data\",\"pointer\":\"/list/01\"}",NULL);
    DATA("{\"path\":\"/a\",\"pointer\":\"\"}",NULL);
    DATA("{\"concat\":[{\"path\":\"/name\"},\"-\",\"\\u00e9\"]}","\"Lu\\u0063-\\u00e9\"");
    DATA("{\"concat\":[\"a\",1]}",NULL);
    DATA("{\"and\":[true,false,true]}","false");
    DATA("{\"or\":[false,true]}","true");
    DATA("{\"and\":[false,1]}",NULL);           /* no short circuit */
    DATA("{\"not\":false}","true");
    DATA("{\"equal\":[{\"literal\":{\"x\":[1,\"A\"],\"y\":null}},{\"object\":{\"y\":null,\"x\":{\"array\":[1.0,\"\\u0041\"]}}}]}","true");
    DATA("{\"equal\":[1,\"1\"]}","false");
    DATA("{\"if\":{\"condition\":true,\"then\":1,\"else\":{\"divide\":[1,0]}}}","1");  /* lazy */
    DATA("{\"if\":{\"condition\":1,\"then\":1,\"else\":2}}",NULL);
    DATA("{\"array\":[]}","[]");
    DATA("{\"array\":[{\"add\":[0.1,0.2]},true]}","[0.3000000000000000444089209850062616169452667236328125,true]");
    DATA("{\"object\":{\"k\":{\"path\":\"/flag\"}}}","{\"k\":true}");
    DATA("{\"lessThan\":[1,2]}","true");
    DATA("{\"lessOrEqual\":[2,2]}","true");
    DATA("{\"greaterThan\":[1,2]}","false");
    DATA("{\"greaterOrEqual\":[2,3]}","false");
    DATA("{\"lessThan\":[1,\"2\"]}",NULL);
    DATA("{\"add\":[{\"path\":\"/data\",\"pointer\":\"/list/0\"},1]}","11");
    DATA("{\"add\":[{\"path\":\"/name\"},1]}",NULL);
    DATA("1e50","1e50");
    DATA("{\"add\":[1e50,1]}",NULL);
    DATA("{\"intentPath\":\"/x\"}",NULL);

    /* Intents. */
    NtJson *intent_payload = doc("{\"x\":4,\"tag\":\"go\"}");
    const NtExpressionIntent intent = {.id=7,.message_sequence=2,.at_us=1000,.value=3.5,.message_id=0,.action_id=0,.payload=intent_payload};
    expect(NT_EXPRESSION_NUMERIC,"{\"add\":[{\"intentField\":\"value\"},{\"intentField\":\"id\"},{\"intentPath\":\"/x\"}]}","14.5",&intent,NULL);
    expect(NT_EXPRESSION_NUMERIC,"{\"intentField\":\"atUs\"}","1000",&intent,NULL);
    expect(NT_EXPRESSION_DATA,"{\"intentPath\":\"/tag\"}","\"go\"",&intent,NULL);
    expect(NT_EXPRESSION_DATA,"{\"multiply\":[{\"intentPath\":\"/x\"},2]}","8",&intent,NULL);
    expect(NT_EXPRESSION_NUMERIC,"{\"intentPath\":\"/tag\"}",NULL,&intent,NULL);

    /* Host leaves: a numeric clock inside arithmetic, a text leaf in concat. */
    const NtExpressionHost host = {.context=NULL,.compile=host_compile,.evaluate=host_evaluate};
    expect(NT_EXPRESSION_NUMERIC,"{\"divide\":[{\"clock\":\"ms\"},1000]}","1.5",NULL,&host);
    expect(NT_EXPRESSION_DATA,"{\"concat\":[{\"name\":1},\"!\"]}","\"lamp!\"",NULL,&host);
    expect(NT_EXPRESSION_NUMERIC,"{\"name\":1}",NULL,NULL,&host);

    /* Bounds: 31 nodes and 8 levels. */
    DATA("{\"add\":[1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1]}","16");
    NUM("{\"add\":[{\"add\":[1,1,1,1,1,1,1,1,1,1,1,1,1,1,1]},{\"add\":[1,1,1,1,1,1,1,1,1,1,1,1,1]}]}","28");
    NUM("{\"add\":[{\"add\":[1,1,1,1,1,1,1,1,1,1,1,1,1,1,1]},{\"add\":[1,1,1,1,1,1,1,1,1,1,1,1,1,1]}]}",NULL);

    /* The levels are the formula's, not those of the JSON it is written in: eight operators, each an object and a list. */
    #define OF7(x) "{\"add\":[1,{\"add\":[1,{\"add\":[1,{\"add\":[1,{\"add\":[1,{\"add\":[1,{\"add\":[1," x "]}]}]}]}]}]}]}"
    NUM(OF7("{\"path\":\"/a\"}"),"9");
    DATA(OF7("{\"path\":\"/a\"}"),"9");
    DATA(OF7("{\"negate\":1}"),NULL);
    expect(NT_EXPRESSION_DATA,"{\"multiply\":[{\"max\":[0,{\"floor\":{\"divide\":[{\"clock\":\"ms\"},1000]}}]},1000]}","1000",NULL,&host);
    /* A literal has the eight levels of a value, wherever it stands. */
    DATA("{\"literal\":[[[[[[[1]]]]]]]}","[[[[[[[1]]]]]]]");
    DATA("{\"if\":{\"condition\":true,\"then\":{\"literal\":[[[[[[[1]]]]]]]},\"else\":0}}","[[[[[[[1]]]]]]]");
    DATA("{\"literal\":[[[[[[[[1]]]]]]]]}",NULL);
    #undef OF7

    /* A clone keeps slots; an expression sees the store it evaluates. */
    NtStore *copy;
    CHECK(nt_store_clone(store,&copy) == NT_RESULT_OK);
    CHECK(nt_store_set_number(copy,a,10) == NT_RESULT_OK && nt_store_number(store,a) == 2);
    CHECK(nt_store_find(copy,"/data") == data && nt_store_json(copy,data) != nt_store_json(store,data));
    nt_store_destroy(copy);

    /* Conditions with Schmitt hysteresis and every leaf evaluated. */
    NtJson *tree = doc("{\"any\":[{\"path\":\"/a\",\"comparison\":\"above\",\"value\":5,\"hysteresis\":1},"
                       "{\"not\":{\"path\":\"/b\",\"comparison\":\"between\",\"min\":-10,\"max\":0}}]}");
    NtCondition *c;
    CHECK(nt_condition_compile(NULL,store,tree,0,&c) == NT_RESULT_OK && nt_condition_nodes(c) == 4);
    CHECK(nt_condition_uses_slot(c,a) && nt_condition_uses_slot(c,b) && !nt_condition_uses_slot(c,flag));
    CHECK(!nt_condition_evaluate(c,store,NULL));
    CHECK(nt_store_set_number(store,a,6) == NT_RESULT_OK && nt_condition_evaluate(c,store,NULL));
    CHECK(nt_store_set_number(store,a,4.5) == NT_RESULT_OK && nt_condition_evaluate(c,store,NULL));   /* held by hysteresis */
    CHECK(nt_store_set_number(store,a,4) == NT_RESULT_OK && !nt_condition_evaluate(c,store,NULL));
    CHECK(nt_store_set_number(store,a,4.5) == NT_RESULT_OK && !nt_condition_evaluate(c,store,NULL));
    bool states[8];
    CHECK(nt_condition_state(c,states,8) == 4 && !states[0] && !states[1] && states[3] && !states[2]);
    nt_condition_destroy(c);
    nt_json_destroy(tree);
    static const char *const invalid[] = {
        "{\"path\":\"/a\",\"comparison\":\"equal\",\"value\":1,\"hysteresis\":1}",
        "{\"path\":\"/a\",\"comparison\":\"between\",\"min\":2,\"max\":1}",
        "{\"path\":\"/a\",\"comparison\":\"above\",\"value\":2000000}",
        "{\"path\":\"/flag\",\"comparison\":\"above\",\"value\":0}",
        "{\"all\":[],\"any\":[]}",
        "{\"all\":[]}",
        "{\"intentValue\":{\"comparison\":\"above\",\"value\":0,\"hysteresis\":1}}",
        "{\"path\":\"/a\",\"comparison\":\"sideways\",\"value\":0}",
    };
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; i++) {
        NtJson *j = doc(invalid[i]);
        c = NULL;
        CHECK(nt_condition_compile(NULL,store,j,0,&c) == NT_RESULT_INVALID_ARGUMENT && !c);
        nt_json_destroy(j);
    }
    NtJson *iv = doc("{\"intentValue\":{\"comparison\":\"at-least\",\"value\":3}}");
    CHECK(nt_condition_compile(NULL,store,iv,0,&c) == NT_RESULT_OK && nt_condition_uses_intent(c));
    CHECK(nt_condition_evaluate(c,store,&intent) && !nt_condition_evaluate(c,store,NULL));
    nt_condition_destroy(c);
    nt_json_destroy(iv);

    nt_json_destroy(intent_payload);
    nt_json_writer_destroy(out);
    nt_store_destroy(store);
    puts("expression ok");
    return 0;
}
