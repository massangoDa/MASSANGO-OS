/* Host-side JS-lite + update-URL persistence test.
 * Build: clang -O1 -o /tmp/js_test tools/js_test.c
 * Run: /tmp/js_test  (exit 0 = all checks pass)
 */
#define MASSANGO_HOST_TEST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../uefi/main.c"

static int fails;
static void check_str(const char *label, const char *got,
                      const char *want)
{
    if (strcmp(got, want) != 0) {
        printf("FAIL %s: got [%s] want [%s]\n", label, got, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}
static void check_int(const char *label, int got, int want)
{
    if (got != want) {
        printf("FAIL %s: got %d want %d\n", label, got, want);
        fails++;
    } else {
        printf("ok   %s\n", label);
    }
}
/* Run a script fresh (vars/funcs reset) and return document.write
 * output in a static buffer. */
static const char *run(const char *script)
{
    g_js_var_count = 0;
    g_js_func_count = 0;
    g_js_class_count = 0;
    g_js_ctx_class[0] = 0;
    g_js_budget = 20000;
    g_js_write_len = 0;
    g_js_write[0] = 0;
    g_js_redirect[0] = 0;
    js_run(script, "https://example.jp/page");
    return g_js_write;
}
static const char *eval(const char *expr)
{
    static char out[512];
    js_eval(expr, out, sizeof(out), "https://example.jp/page");
    return out;
}

int main(void)
{
    g_fb_w = 1920; g_fb_h = 1080; g_fb_pitch = 1920;
    g_pixel_format = 1; g_scale256 = 384;
    g_back = calloc(1920 * 1080, 4);
    g_fb = calloc(1920 * 1080, 4);
    g_wallpaper = calloc(1920 * 1080, 4);

    /* arithmetic and precedence */
    check_str("add", eval("1+2*3"), "7");
    check_str("paren", eval("(1+2)*3"), "9");
    check_str("div", eval("7/2"), "3.5");
    check_str("mod", eval("7%3"), "1");
    check_str("sub neg", eval("3-10"), "-7");
    check_str("concat", eval("'a'+1+'b'"), "a1b");
    check_str("str plus num", eval("'5'+3"), "53");
    check_str("num plus str", eval("5+'3'"), "53");
    check_str("str var plus", run("var s='5';"
                                  "document.write(s+3);"), "53");
    check_str("num var plus", run("var s=5;"
                                  "document.write(s+3);"), "8");
    check_str("float", eval("0.1+0.2"), "0.3");
    check_str("unary", eval("-5+3"), "-2");
    check_str("not", eval("!0"), "true");
    check_str("not str", eval("!'x'"), "false");

    /* comparison / logic / ternary */
    check_str("lt", eval("2<3"), "true");
    check_str("ge", eval("3>=4"), "false");
    check_str("eq num", eval("5=='5'"), "true");
    check_str("ne", eval("'a'!='b'"), "true");
    check_str("str cmp", eval("'abc'<'abd'"), "true");
    check_str("and", eval("1&&2"), "2");
    check_str("or", eval("''||'fallback'"), "fallback");
    check_str("ternary", eval("3>2?'yes':'no'"), "yes");
    check_str("ternary2", eval("3<2?'yes':'no'"), "no");

    /* variables, compound assign, ++ */
    check_str("vars", run("var a=5,b=3; document.write(a*b);"), "15");
    check_str("compound", run("var s='x'; s+='y'; s+=1;"
                              "document.write(s);"), "xy1");
    check_str("compound num", run("var n=10; n-=4; n*=2; n/=3;"
                                  "document.write(n);"), "4");
    check_str("plusplus", run("var i=1; i++; ++i; i--;"
                              "document.write(i);"), "2");
    check_str("length", run("var s='hello';"
                            "document.write(s.length);"), "5");
    check_str("template", run("var n='mass';"
                              "document.write(`hi ${n} ${1+1}`);"),
              "hi mass 2");
    check_str("write multi", run("document.write('a',1,'b');"),
              "a1b");

    /* if / else / else-if, braced and single-statement */
    check_str("if", run("var x=7; if(x>5){document.write('big');}"
                        "else{document.write('small');}"), "big");
    check_str("else", run("var x=2; if(x>5){document.write('big');}"
                          "else{document.write('small');}"), "small");
    check_str("else-if", run("var x=5;"
                             "if(x>9){document.write('A');}"
                             "else if(x>3){document.write('B');}"
                             "else{document.write('C');}"), "B");
    check_str("else-if skip", run("var x=20;"
                                  "if(x>9){document.write('A');}"
                                  "else if(x>3){document.write('B');}"
                                  "else{document.write('C');}"), "A");
    check_str("if single", run("if(1) document.write('one');"
                               "document.write('done');"), "onedone");
    check_str("if single skip", run("if(0) document.write('one');"
                                    "document.write('done');"), "done");

    /* loops */
    check_str("for", run("var s=''; for(var i=0;i<4;i++){s+=i;}"
                         "document.write(s);"), "0123");
    check_str("for sum", run("var t=0; for(var i=1;i<=10;i++){t+=i;}"
                             "document.write(t);"), "55");
    check_str("while", run("var i=0,s=''; while(i<3){s+='x'; i++;}"
                           "document.write(s);"), "xxx");
    check_str("nested for", run("var s='';"
                                "for(var i=0;i<2;i++){"
                                "for(var j=0;j<2;j++){s+=i*2+j;}}"
                                "document.write(s);"), "0123");
    check_str("loop guard", run("var i=0; while(1){i++;}"
                                "document.write('end');"), "end");

    /* functions */
    check_str("func", run("function add(a,b){return a+b;}"
                          "document.write(add(20,22));"), "42");
    check_str("func shadow", run("var x=1;"
                                 "function f(x){return x+1;}"
                                 "document.write(f(10)+','+x);"),
              "11,1");
    check_str("func nested call", run("function d(n){return n*2;}"
                                      "document.write(d(d(3))+d(1));"),
              "14");
    check_str("func if", run("function sign(n){"
                             "if(n<0){return 'neg';} return 'pos';}"
                             "document.write(sign(-1)+sign(2));"),
              "negpos");
    check_str("func stmt", run("function hi(){document.write('hi');}"
                               "hi(); hi();"), "hihi");

    /* builtins */
    check_str("parseInt", eval("parseInt('42px')"), "42");
    check_str("parseFloat", eval("parseFloat('2.5kg')"), "2.5");
    check_str("floor", eval("Math.floor(3.9)"), "3");
    check_str("ceil", eval("Math.ceil(3.1)"), "4");
    check_str("round", eval("Math.round(2.5)"), "3");
    check_str("max", eval("Math.max(3,9)"), "9");
    check_str("min", eval("Math.min(3,9)"), "3");
    check_str("abs", eval("Math.abs(-4)"), "4");

    /* regression: old behaviour still works */
    check_str("redirect", (run("location.href='/next';"),
                           g_js_redirect),
              "https://example.jp/next");
    check_str("unknown call", run("document.write(foo(1)+'x');"),
              "x");
    check_str("console ignored",
              run("console.log('noise'); document.write('ok');"),
              "ok");

    /* through the HTML parser: script output becomes page text */
    parse_html_page("<p>before</p><script>var t=0;"
                    "for(var i=1;i<=4;i++){t+=i;}"
                    "document.write('<p>sum='+t+'</p>');</script>"
                    "<p>after</p>",
                    "https://example.jp/", 0, 0);
    int found = 0;
    for (int i = 0; i < g_page_count; i++)
        if (strstr(g_page_lines[i], "sum=10"))
            found = 1;
    check_int("html script loop", found, 1);

    /* string methods + index access */
    check_str("upper var", run("var s='Massango';"
                               "document.write(s.toUpperCase());"),
              "MASSANGO");
    check_str("lower lit", eval("'AbC'.toLowerCase()"), "abc");
    check_str("trim", eval("'  hi  '.trim()"), "hi");
    check_str("trimStart", eval("'  hi  '.trimStart()"), "hi  ");
    check_str("indexOf", eval("'hello'.indexOf('ll')"), "2");
    check_str("indexOf miss", eval("'hello'.indexOf('z')"), "-1");
    check_str("indexOf from", eval("'aXaX'.indexOf('X',2)"), "3");
    check_str("lastIndexOf", eval("'aXaX'.lastIndexOf('X')"), "3");
    check_str("includes", eval("'hello'.includes('ell')"), "true");
    check_str("startsWith", eval("'hello'.startsWith('he')"), "true");
    check_str("endsWith", eval("'hello'.endsWith('lo')"), "true");
    check_str("slice", eval("'hello'.slice(1,3)"), "el");
    check_str("slice neg", eval("'hello'.slice(-2)"), "lo");
    check_str("substring swap", eval("'hello'.substring(3,1)"), "el");
    check_str("substr", eval("'hello'.substr(1,2)"), "el");
    check_str("charAt", eval("'hello'.charAt(1)"), "e");
    check_str("charAt oob", eval("'hi'.charAt(9)"), "");
    check_str("index access", run("var s='abc';"
                                  "document.write(s[0]+s[2]);"), "ac");
    check_str("lit index", eval("'xyz'[1]"), "y");
    check_str("replace", eval("'a-b-a'.replace('a','X')"), "X-b-a");
    check_str("replace miss", eval("'abc'.replace('z','X')"), "abc");
    check_str("repeat", eval("'ab'.repeat(3)"), "ababab");
    check_str("padStart", eval("'7'.padStart(3,'0')"), "007");
    check_str("padEnd", eval("'7'.padEnd(3,'.')"), "7..");
    check_str("concat", eval("'a'.concat('b','c')"), "abc");
    check_str("chain", eval("'  Hello '.trim().toLowerCase()"),
              "hello");
    check_str("method length", eval("'hello'.toUpperCase().length"),
              "5");
    check_str("num toString", run("var n=42;"
                                  "document.write(n.toString()+'!');"),
              "42!");
    check_str("charCodeAt", eval("'A'.charCodeAt(0)"), "65");
    check_str("fromCharCode", eval("String.fromCharCode(66)"), "B");
    check_str("jp charAt", run("var s='\xe3\x81\x82\xe3\x81\x84';"
                               "document.write(s.charAt(0));"),
              "\xe3\x81\x82");
    check_str("method in if",
              run("var u='/login';"
                  "if(u.includes('login')){document.write('L');}"),
              "L");
    check_str("unknown method", eval("'abc'.frobnicate()+'x'"), "x");

    /* arrays: literal, index, length, methods, split, for-of */
    check_str("arr write", run("var a=[1,2,3];"
                               "document.write(a);"), "1,2,3");
    check_str("arr index", run("var a=['x','y','z'];"
                               "document.write(a[0]+a[2]+a[9]);"), "xz");
    check_str("arr length", run("var a=[1,2,3,4];"
                                "document.write(a.length);"), "4");
    check_str("arr empty", run("var a=[];"
                               "document.write(a.length+'/'+a);"), "0/");
    check_str("arr num index add",
              run("var a=[10,20]; document.write(a[0]+1);"), "11");
    check_str("arr join", run("var a=['a','b','c'];"
                              "document.write(a.join('-'));"), "a-b-c");
    check_str("arr join default",
              eval("[1,2].join()"), "1,2");
    check_str("arr push", run("var a=[1,2]; a.push(3);"
                              "document.write(a+'/'+a.length);"),
              "1,2,3/3");
    check_str("arr push ret", run("var a=[];"
                                  "document.write(a.push('x'));"), "1");
    check_str("arr pop", run("var a=[1,2,3];"
                             "document.write(a.pop()+'/'+a);"), "3/1,2");
    check_str("arr pop empty", run("var a=[];"
                                   "document.write('['+a.pop()+']');"),
              "[]");
    check_str("arr indexOf", run("var a=['a','b','a'];"
                                 "document.write(a.indexOf('b')+','+"
                                 "a.lastIndexOf('a')+','+"
                                 "a.indexOf('z'));"), "1,2,-1");
    check_str("arr includes", eval("['x','y'].includes('y')"), "true");
    check_str("arr slice", run("var a=[1,2,3,4];"
                               "document.write(a.slice(1,3));"), "2,3");
    check_str("arr slice neg", eval("[1,2,3].slice(-2)"), "2,3");
    check_str("arr concat", eval("[1,2].concat(3,4)"), "1,2,3,4");
    check_str("arr reverse", eval("[1,2,3].reverse()"), "3,2,1");
    check_str("arr assign idx", run("var a=[1,2,3]; a[1]=9;"
                                    "document.write(a);"), "1,9,3");
    check_str("arr extend idx", run("var a=[1]; a[2]=3;"
                                    "document.write(a+'/'+a.length);"),
              "1,,3/3");
    check_str("arr loop sum",
              run("var a=[5,10,15],t=0;"
                  "for(var i=0;i<a.length;i++){t+=a[i];}"
                  "document.write(t);"), "30");
    check_str("for-of", run("var s='';"
                            "for(var x of ['a','b','c']){s+=x;}"
                            "document.write(s);"), "abc");
    check_str("for-of var", run("var a=[1,2,3],t=0;"
                                "for(var n of a){t+=n;}"
                                "document.write(t);"), "6");
    check_str("for-of nested",
              run("var s='';"
                  "for(var a of [1,2]){for(var b of ['x','y'])"
                  "{s+=a+b;}}"
                  "document.write(s);"), "1x1y2x2y");
    check_str("split", run("var p='a,b,c'.split(',');"
                           "document.write(p.length+':'+p[1]);"), "3:b");
    check_str("split join", eval("'2026-12-17'.split('-').join('/')"),
              "2026/12/17");
    check_str("split chars", eval("'abc'.split('')"), "a,b,c");
    check_str("split limit", eval("'a,b,c'.split(',',2)"), "a,b");
    check_str("split miss", eval("'abc'.split('z')"), "abc");
    check_str("arr plus str", run("var a=[1,2];"
                                  "document.write(a+'!');"), "1,2!");
    check_str("arr template", run("var a=[1,2];"
                                  "document.write(`[${a}]`);"), "[1,2]");
    check_str("arr func arg/ret",
              run("function dbl(a){var r=[];"
                  "for(var x of a){r.push(x*2);} return r;}"
                  "document.write(dbl([1,2,3]));"), "2,4,6");
    check_str("arr ternary", run("var a=1?[7,8]:[9];"
                                 "document.write(a[1]);"), "8");
    check_str("arr truthy empty",
              run("var a=[]; if(a){document.write('T');}"
                  "document.write(!a);"), "Tfalse");
    check_str("arr nested flat", eval("[[1,2],3]"), "1,2,3");
    check_str("str index still", eval("'abc'[1]"), "b");
    check_str("str length still", eval("'hello'.length"), "5");

    /* objects: literal, dot/bracket access, assign, keys/values,
     * hasOwnProperty, in, for-in, spread, JSON, typeof */
    check_str("obj dot", run("var o={name:'mass',age:20};"
                             "document.write(o.name+','+o.age);"),
              "mass,20");
    check_str("obj bracket", run("var o={a:1,b:2}; var k='b';"
                                 "document.write(o['a']+o[k]);"), "3");
    check_str("obj missing", run("var o={a:1};"
                                 "document.write('['+o.zzz+']');"),
              "[]");
    check_str("obj quoted key",
              run("var o={'first-name':'x',\"y z\":2};"
                  "document.write(o['first-name']+o['y z']);"), "x2");
    check_str("obj shorthand",
              run("var name='mass',age=20; var o={name,age};"
                  "document.write(o.name+o.age);"), "mass20");
    check_str("obj computed",
              run("var k='dyn'; var o={[k]:7};"
                  "document.write(o.dyn);"), "7");
    check_str("obj dup key", run("var o={a:1,a:2};"
                                 "document.write(o.a);"), "2");
    check_str("obj assign dot",
              run("var o={a:1}; o.b=2; o.a=9;"
                  "document.write(o.a+','+o.b);"), "9,2");
    check_str("obj assign bracket",
              run("var o={}; o['x']=5; document.write(o.x);"), "5");
    check_str("obj compound",
              run("var o={n:1,s:'a'}; o.n+=4; o.s+='b'; o.n++;"
                  "document.write(o.n+','+o.s);"), "6,ab");
    check_str("obj delete",
              run("var o={a:1,b:2}; delete o.a;"
                  "document.write('['+o.a+']'+o.b);"), "[]2");
    check_str("obj keys", run("var o={a:1,b:2};"
                              "document.write(Object.keys(o));"),
              "a,b");
    check_str("obj values", run("var o={a:1,b:2};"
                                "document.write(Object.values(o));"),
              "1,2");
    check_str("obj keys join",
              eval("Object.keys({x:1,y:2}).join('-')"), "x-y");
    check_str("obj hasOwn",
              run("var o={a:1};"
                  "document.write(o.hasOwnProperty('a')+','+"
                  "o.hasOwnProperty('z'));"), "true,false");
    check_str("obj in", run("var o={a:1};"
                            "document.write(('a' in o)+','+"
                            "('z' in o));"), "true,false");
    check_str("arr in", eval("1 in [10,20]"), "true");
    check_str("obj for-in",
              run("var o={a:1,b:2},s='';"
                  "for(var k in o){s+=k+o[k];}"
                  "document.write(s);"), "a1b2");
    check_str("arr for-in",
              run("var s=''; for(var i in ['x','y']){s+=i;}"
                  "document.write(s);"), "01");
    check_str("obj spread",
              run("var base={a:1,b:2}; var o={...base,b:9,c:3};"
                  "document.write(o.a+','+o.b+','+o.c);"), "1,9,3");
    check_str("arr spread", eval("[0,...[1,2],3]"), "0,1,2,3");
    check_str("obj assign merge",
              run("var o=Object.assign({a:1},{b:2});"
                  "document.write(o.a+o.b);"), "3");
    check_str("obj display", run("var o={a:1};"
                                 "document.write(o);"),
              "[object Object]");
    check_str("obj plus str", run("var o={};"
                                  "document.write(o+'!');"),
              "[object Object]!");
    check_str("obj truthy empty",
              run("var o={}; if(o){document.write('T');}"
                  "document.write(!o);"), "Tfalse");
    check_str("obj literal postfix", eval("({a:42}).a"), "42");
    check_str("obj literal bracket", eval("({a:42})['a']"), "42");
    check_str("obj prop method",
              run("var o={name:'mass'};"
                  "document.write(o.name.toUpperCase());"), "MASS");
    check_str("obj prop length",
              run("var o={name:'mass'};"
                  "document.write(o.name.length);"), "4");
    check_str("obj length prop",
              run("var o={length:3}; document.write(o.length);"),
              "3");
    check_str("obj func arg/ret",
              run("function mk(n){return {name:n,twice:n+n};}"
                  "var o=mk('ab');"
                  "document.write(o.name+','+o.twice);"), "ab,abab");
    check_str("obj func param",
              run("function get(o){return o.x+1;}"
                  "document.write(get({x:41}));"), "42");
    check_str("obj ternary",
              run("var o=1?{a:7}:{a:9}; document.write(o.a);"),
              "7");
    check_str("typeof obj", run("var o={}; var a=[];"
                                "document.write(typeof o+','+"
                                "typeof a+','+typeof 1+','+"
                                "typeof 's'+','+typeof true);"),
              "object,object,number,string,boolean");
    check_str("json stringify obj",
              run("var o={name:'mass',age:20,ok:true};"
                  "document.write(JSON.stringify(o));"),
              "{\"name\":\"mass\",\"age\":20,\"ok\":true}");
    check_str("json stringify arr",
              eval("JSON.stringify([1,'a',true])"),
              "[1,\"a\",true]");
    check_str("json parse obj",
              run("var o=JSON.parse('{\"a\":1,\"b\":\"x\"}');"
                  "document.write(o.a+o.b);"), "1x");
    check_str("json parse arr",
              run("var a=JSON.parse('[10,20,30]');"
                  "document.write(a.length+':'+a[1]);"), "3:20");
    check_str("json roundtrip",
              run("var o=JSON.parse(JSON.stringify({a:1,b:'x'}));"
                  "document.write(o.a+o.b);"), "1x");
    check_str("json parse nested flat",
              run("var o=JSON.parse('{\"a\":{\"b\":2}}');"
                  "document.write(o.a);"), "{\"b\":2}");
    check_str("obj nested flat",
              run("var o={a:{b:2}}; document.write(o.a);"),
              "[object Object]");
    check_str("obj in array",
              run("var a=[{x:1}]; document.write(a[0]);"),
              "[object Object]");
    check_str("obj template",
              run("var o={a:1}; document.write(`[${o}]`);"),
              "[[object Object]]");
    check_str("obj string ctor",
              run("var o={}; document.write(String(o));"),
              "[object Object]");

    /* arrow functions, function expressions, array callbacks */
    check_str("arrow var",
              run("var f=x=>x*2; document.write(f(21));"), "42");
    check_str("arrow paren params",
              run("var f=(a,b)=>a+b; document.write(f(3,4));"), "7");
    check_str("arrow no params",
              run("var f=()=>9; document.write(f());"), "9");
    check_str("arrow block",
              run("var f=x=>{ var y=x+1; return y*10; };"
                  "document.write(f(4));"), "50");
    check_str("arrow iife", eval("(x=>x+1)(41)"), "42");
    check_str("fn expr",
              run("var f=function(x){ return x*x; };"
                  "document.write(f(9));"), "81");
    check_str("fn expr named",
              run("var f=function g(x){ return x+1; };"
                  "document.write(f(1)+g(2));"), "5");
    check_str("typeof arrow",
              run("var f=x=>x; document.write(typeof f);"),
              "function");
    check_str("arrow truthy",
              run("var f=x=>x; document.write(f?'y':'n');"), "y");
    check_str("arrow ternary body",
              run("var f=x=>x>0?'pos':'neg';"
                  "document.write(f(1)+f(-1));"), "posneg");
    check_str("arrow obj return",
              run("var f=()=>({a:7}); document.write(f().a);"), "7");
    check_str("arrow global capture",
              run("var k=10; var f=x=>x+k;"
                  "document.write(f(5));"), "15");
    check_str("map arrow",
              run("var a=[1,2,3];"
                  "document.write(a.map(x=>x*2).join('-'));"),
              "2-4-6");
    check_str("map index",
              run("document.write([10,10,10].map((v,i)=>v+i));"),
              "10,11,12");
    check_str("filter arrow",
              run("document.write([1,2,3,4].filter(x=>x%2==0));"),
              "2,4");
    check_str("map filter chain",
              run("document.write([1,2,3,4]"
                  ".filter(x=>x>1).map(x=>x*x).join('+'));"),
              "4+9+16");
    check_str("forEach",
              run("var s=0; [1,2,3].forEach(x=>{ s+=x; });"
                  "document.write(s);"), "6");
    check_str("find",
              run("document.write([5,12,8].find(x=>x>10));"), "12");
    check_str("find none",
              run("document.write([5,8].find(x=>x>10));"),
              "undefined");
    check_str("findIndex",
              run("document.write([5,12,8].findIndex(x=>x>10));"),
              "1");
    check_str("some every",
              run("document.write([1,2,3].some(x=>x>2)+':'"
                  "+[1,2,3].every(x=>x>0)+':'"
                  "+[1,2].every(x=>x>1));"),
              "true:true:false");
    check_str("reduce init",
              run("document.write([1,2,3].reduce((a,x)=>a+x,100));"),
              "106");
    check_str("reduce no init",
              run("document.write([1,2,3,4].reduce((a,x)=>a*x));"),
              "24");
    check_str("reduce strings",
              run("document.write(['a','b'].reduce((a,x)=>a+x,''));"),
              "ab");
    check_str("sort comparator",
              run("document.write([3,1,10,2].sort((a,b)=>a-b));"),
              "1,2,3,10");
    check_str("sort default",
              run("document.write(['b','a','c'].sort());"), "a,b,c");
    check_str("callback named fn",
              run("function dbl(x){ return x*2; }"
                  "document.write([1,2].map(dbl));"), "2,4");
    check_str("callback var fn",
              run("var f=x=>x+100;"
                  "document.write([1,2].map(f));"), "101,102");
    check_str("arrow in ternary",
              run("var f=true?x=>x+1:x=>x+2;"
                  "document.write(f(10));"), "11");

    /* default + rest parameters */
    check_str("default arg",
              run("function f(a,b=10){ return a+b; }"
                  "document.write(f(1)+':'+f(1,2));"), "11:3");
    check_str("default undefined",
              run("function f(a=5){ return a; }"
                  "document.write(f(undefined)+':'+f(0));"), "5:0");
    check_str("default earlier param",
              run("function f(a,b=a*2){ return b; }"
                  "document.write(f(3)+':'+f(3,9));"), "6:9");
    check_str("default string comma",
              run("function f(a='x,y',b=1){ return a+b; }"
                  "document.write(f());"), "x,y1");
    check_str("default array",
              run("function f(a=[1,2]){ return a.length; }"
                  "document.write(f()+':'+f([9]));"), "2:1");
    check_str("default call",
              run("function g(){ return 7; }"
                  "function f(a=g()){ return a; }"
                  "document.write(f());"), "7");
    check_str("arrow default",
              run("var f=(a,b=3)=>a*b;"
                  "document.write(f(2)+':'+f(2,4));"), "6:8");
    check_str("fn expr default",
              run("var f=function(a=8){ return a; };"
                  "document.write(f());"), "8");
    check_str("rest collect",
              run("function f(a,...r){ return a+':'+r.join('-')"
                  "+':'+r.length; }"
                  "document.write(f(1,2,3,4));"), "1:2-3-4:3");
    check_str("rest empty",
              run("function f(a,...r){ return r.length; }"
                  "document.write(f(1)+':'+f());"), "0:0");
    check_str("rest only",
              run("var f=(...r)=>r.reduce((a,x)=>a+x,0);"
                  "document.write(f(1,2,3,4,5,6));"), "21");
    check_str("rest strings",
              run("function f(...r){ return r.join(' '); }"
                  "document.write(f('a','b','c'));"), "a b c");
    check_str("default+rest",
              run("function f(a=1,...r){ return a+'/'+r.length; }"
                  "document.write(f()+':'+f(9,8,7));"), "1/0:9/2");
    check_str("rest index",
              run("function f(...r){ return r[1]; }"
                  "document.write(f(10,20,30));"), "20");
    check_str("iife rest",
              run("document.write(((...r)=>r.length)(1,2,3,4,5));"),
              "5");
    check_str("param shadow restore",
              run("var b=99; function f(a,b=1){ return b; }"
                  "document.write(f(0)+':'+b);"), "1:99");

    /* destructuring: declarations, params, assignment */
    check_str("destructure obj",
              run("var o={a:1,b:2,c:3};"
                  "var {a,b:x,d=9,...r}=o;"
                  "document.write(a+':'+x+':'+d+':'+r.c+':'"
                  "+Object.keys(r).length);"), "1:2:9:3:1");
    check_str("destructure arr",
              run("var [p,,q=5,...rest]=[10,20];"
                  "document.write(p+':'+q+':'+rest.length);"),
              "10:5:0");
    check_str("destructure arr rest",
              run("var [a,...r]=[1,2,3,4];"
                  "document.write(a+':'+r.join('-'));"), "1:2-3-4");
    check_str("destructure swap",
              run("var a=1,b=2; [a,b]=[b,a];"
                  "document.write(a+':'+b);"), "2:1");
    check_str("destructure assign obj",
              run("var a; ({a}={a:11}); document.write(a);"), "11");
    check_str("destructure param obj",
              run("function f({x,y=3}){ return x+y; }"
                  "document.write(f({x:4})+':'+f({x:1,y:1}));"),
              "7:2");
    check_str("destructure param arr arrow",
              run("var g=([m,n])=>m*n; document.write(g([6,7]));"),
              "42");
    check_str("destructure param whole default",
              run("function h({x}={x:8}){ return x; }"
                  "document.write(h()+':'+h({x:2}));"), "8:2");
    check_str("destructure param shadow restore",
              run("var a=99; function f({a}){ return a; }"
                  "document.write(f({a:1})+':'+a);"), "1:99");
    check_str("destructure string + length",
              run("var [s1,s2]='hi'; var {length}=[1,2,3];"
                  "document.write(s1+':'+s2+':'+length);"),
              "h:i:3");
    check_str("destructure json",
              run("var {name,age}=JSON.parse("
                  "'{\"name\":\"mass\",\"age\":20}');"
                  "document.write(name+':'+(age+1));"), "mass:21");
    check_str("destructure missing undefined",
              run("var {z}={}; document.write(z+':'+typeof z);"),
              "undefined:undefined");
    check_str("destructure multi declarator",
              run("var {a}={a:5}, b=6;"
                  "document.write(a+':'+b);"), "5:6");
    check_str("destructure quoted + computed key",
              run("var {'a-b':v}={'a-b':7}; var k='a';"
                  "var {[k]:w}={a:3};"
                  "document.write(v+':'+w);"), "7:3");
    check_str("destructure nested default",
              run("var {a:{b}={b:4}}={}; document.write(b);"), "4");
    check_str("destructure default expr",
              run("var {a=1+2,b='x,y'}={};"
                  "document.write(a+':'+b);"), "3:x,y");
    check_str("destructure num stays num",
              run("var {a}={a:5}; document.write(a+1);"), "6");


    /* optional chaining ?. and nullish coalescing ?? */
    check_str("opt chain prop",
              run("var o={a:5}; document.write(o?.a+':'+o?.b);"),
              "5:undefined");
    check_str("opt chain null base",
              run("var o=null; document.write(o?.a+':'+o?.a.b.c);"),
              "undefined:undefined");
    check_str("opt chain missing var",
              run("document.write(nope?.a);"), "undefined");
    /* nested o?.a?.b flattens like o.a.b in this engine;
     * o?.a?.length still resolves through the property */
    check_str("opt chain nested",
              run("var o={a:'xyz'}; document.write(o?.a?.length+"
                  "':'+o?.x?.y);"), "3:undefined");
    check_str("opt chain method",
              run("var s='hi'; var t=null;"
                  "document.write(s?.toUpperCase()+':'+"
                  "t?.toUpperCase());"), "HI:undefined");
    check_str("opt chain method skips args",
              run("var n=0; function inc(){n++;return 1;}"
                  "var t=null; t?.foo(inc());"
                  "document.write(n);"), "0");
    check_str("opt chain index",
              run("var a=[7,8]; var b=null;"
                  "document.write(a?.[1]+':'+b?.[0]+':'+a?.length);"),
              "8:undefined:2");
    check_str("opt chain call",
              run("function f(x){return x+1;} var g=null;"
                  "document.write(f?.(4)+':'+g?.(4));"),
              "5:undefined");
    check_str("opt chain call result",
              run("function f(){return null;}"
                  "document.write(f()?.x+':'+f()?.x.y);"),
              "undefined:undefined");
    check_str("opt chain literal",
              run("document.write('hi'?.length+':'+"
                  "({a:3})?.a);"), "2:3");
    check_str("nullish basics",
              run("document.write((null?""?'d')+':'+"
                  "(undefined?""?'e')+':'+(0?""?'f')+':'+"
                  "(false?""?'g'));"), "d:e:0:false");
    check_str("nullish chain with opt",
              run("var o=null; var p={a:0};"
                  "document.write((o?.a?""?'none')+':'+(p?.a?""?'none'));"),
              "none:0");
    check_str("nullish precedence",
              run("document.write(null??1+2);"), "3");
    check_str("nullish ternary still works",
              run("var a=null; document.write(a?""?'x'==='x'?'yes':'no');"),
              "yes");
    check_str("opt chain in template",
              run("var o=null; document.write(`v=${o?.a?""?'none'}`);"),
              "v=none");
    check_str("opt chain arrow body",
              run("var f=o=>o?.a?""?'none';"
                  "document.write(f(null)+':'+f({a:2}));"),
              "none:2");

    /* logical assignment ??= / ||= / &&= (statement form;
     * ?""?= breaks the C trigraph ??= in string literals) */
    check_str("nullish assign null",
              run("var a=null; a ?""?= 5; document.write(a);"),
              "5");
    check_str("nullish assign keeps 0/false",
              run("var a=0; a ?""?= 5; var b=false; b ?""?= 6;"
                  "document.write(a+':'+b);"), "0:false");
    check_str("nullish assign missing var",
              run("a ?""?= 'x'; document.write(a);"), "x");
    check_str("or assign falsy/truthy",
              run("var a=0; a ||= 5; var b='hi'; b ||= 6;"
                  "var c=''; c ||= 'd';"
                  "document.write(a+':'+b+':'+c);"), "5:hi:d");
    check_str("and assign truthy/falsy",
              run("var a=1; a &&= 5; var b=0; b &&= 6;"
                  "var c='x'; c &&= 'y';"
                  "document.write(a+':'+b+':'+c);"), "5:0:y");
    check_str("logical assign short-circuits rhs",
              run("var n=0; function inc(){n++;return 9;}"
                  "var a=1; a ?""?= inc(); a ||= inc();"
                  "var b=0; b &&= inc();"
                  "var c=null; c ?""?= inc();"
                  "document.write(n+':'+a+':'+b+':'+c);"),
              "1:1:0:9");
    check_str("logical assign typed rhs",
              run("var a=null; a ?""?= 2+3;"
                  "document.write(a+1);"), "6");
    check_str("logical assign array rhs kept",
              run("var a=[1,2]; a ?""?= [9];"
                  "document.write(a.length+':'+a[1]);"), "2:2");
    check_str("logical assign obj prop",
              run("var o={a:null,b:0,c:3}; o.a ?""?= 1;"
                  "o.b ||= 2; o.c &&= 4; o.d ?""?= 5;"
                  "document.write(o.a+':'+o.b+':'+o.c+':'+o.d);"),
              "1:2:4:5");
    check_str("logical assign obj prop keeps",
              run("var o={a:0,b:'x',c:null}; o.a ?""?= 1;"
                  "o.b ||= 2; o.c &&= 3;"
                  "document.write(o.a+':'+o.b+':'+o.c);"),
              "0:x:null");
    check_str("logical assign index",
              run("var a=[null,0,3]; a[0] ?""?= 1; a[1] ||= 2;"
                  "a[2] &&= 4;"
                  "document.write(a[0]+':'+a[1]+':'+a[2]);"),
              "1:2:4");
    check_str("logical assign index obj",
              run("var o={a:null}; o['a'] ?""?= 7;"
                  "o['b'] ||= 8;"
                  "document.write(o.a+':'+o.b);"), "7:8");
    check_str("logical assign in loop",
              run("var a=null; for(var i=0;i<3;i++){ a ?""?= i; }"
                  "document.write(a);"), "0");
    check_str("plain nullish stmt still expr",
              run("var a=null; a ?""? 5; document.write(a);"),
              "null");

    /* bitwise / shift / exponent (v1.15.26) */
    check_str("bit and", eval("6 & 3"), "2");
    check_str("bit or", eval("6 | 3"), "7");
    check_str("bit xor", eval("6 ^ 3"), "5");
    check_str("bit not", eval("~5"), "-6");
    check_str("bit not neg", eval("~-1"), "0");
    check_str("shift left", eval("1 << 10"), "1024");
    check_str("shift right", eval("-8 >> 2"), "-2");
    check_str("shift unsigned", eval("-1 >>> 0"), "4294967295");
    check_str("shift unsigned 8", eval("-1 >>> 8"), "16777215");
    check_str("shift count mask", eval("1 << 33"), "2");
    check_str("bit truncates", eval("5.9 | 0"), "5");
    check_str("bit wraps", eval("4294967296 | 0"), "0");
    check_str("bit precedence", eval("1 | 2 & 3 ^ 4"), "7");
    check_str("shift precedence", eval("1 + 2 << 3"), "24");
    check_str("bit vs cmp", eval("1 & 3 == 3"), "1");
    check_str("hash idiom",
              run("var h=0; var s='abc';"
                  "for(var i=0;i<s.length;i++)"
                  " h=((h<<5)-h+s.charCodeAt(i))|0;"
                  "document.write(h);"), "96354");
    check_str("pow", eval("2 ** 10"), "1024");
    check_str("pow right assoc", eval("2 ** 3 ** 2"), "512");
    check_str("pow precedence", eval("2 * 3 ** 2"), "18");
    check_str("pow neg exp", eval("2 ** -2"), "0.25");
    check_str("pow frac", eval("9 ** 0.5"), "3");
    check_str("pow frac2", eval("2 ** 0.5"), "1.414214");
    check_str("math pow", eval("Math.pow(3, 4)"), "81");
    check_str("math sqrt", eval("Math.sqrt(144)"), "12");
    check_str("compound bit",
              run("var a=6; a &= 3; var b=6; b |= 3;"
                  "var c=6; c ^= 3; var d=1; d <<= 4;"
                  "var e=-8; e >>= 2; var f=-1; f >>>= 8;"
                  "var g=2; g **= 5;"
                  "document.write(a+':'+b+':'+c+':'+d+':'+e+':'+f+':'+g);"),
              "2:7:5:16:-2:16777215:32");
    check_str("compound bit prop",
              run("var o={a:6,b:1}; o.a &= 3; o.b <<= 5;"
                  "document.write(o.a+':'+o.b);"), "2:32");
    check_str("logical still logical",
              run("var a=0; a ||= 7; var b=1; b &&= 8;"
                  "document.write(a+':'+b);"), "7:8");

    /* switch / break / continue (v1.15.27) */
    check_str("switch basic",
              run("var x=2; var r=''; switch(x){case 1:r='one';break;"
                  "case 2:r='two';break;default:r='other';}"
                  "document.write(r);"), "two");
    check_str("switch fallthrough",
              run("var r=''; switch(1){case 1:r+='a';case 2:r+='b';"
                  "break;case 3:r+='c';} document.write(r);"), "ab");
    check_str("switch default middle fallthrough",
              run("var r=''; switch(9){case 1:r+='a';break;"
                  "default:r+='d';case 2:r+='b';} document.write(r);"),
              "db");
    check_str("switch no match no default",
              run("var r='x'; switch(9){case 1:r='a';}"
                  "document.write(r);"), "x");
    check_str("switch strict string vs number",
              run("var r=''; switch('1'){case 1:r='num';break;"
                  "case '1':r='str';break;default:r='d';}"
                  "document.write(r);"), "str");
    check_str("switch strict number vs string",
              run("var r=''; switch(1){case '1':r='str';break;"
                  "default:r='d';} document.write(r);"), "d");
    check_str("switch expr cases in order",
              run("var n=0; function f(v){n++;return v;}"
                  "var r=''; switch(2){case f(1):r='a';break;"
                  "case f(2):r='b';break;case f(3):r='c';}"
                  "document.write(r+':'+n);"), "b:2");
    check_str("switch grouped cases",
              run("function g(x){var r='';switch(x){case 1:case 2:"
                  "r='low';break;case 3:r='high';break;default:"
                  "r='?';}return r;}"
                  "document.write(g(1)+g(2)+g(3)+g(9));"),
              "lowlowhigh?");
    check_str("switch return inside",
              run("function g(x){switch(x){case 1:return 'one';"
                  "default:return 'other';}}"
                  "document.write(g(1)+':'+g(5));"), "one:other");
    check_str("switch in loop break only switch",
              run("var r=''; for(var i=0;i<3;i++){switch(i){"
                  "case 1:r+='x';break;default:r+=i;}}"
                  "document.write(r);"), "0x2");
    check_str("continue in switch in loop",
              run("var r=''; for(var i=0;i<4;i++){switch(i){"
                  "case 2:continue;default:r+=i;}}"
                  "document.write(r);"), "013");
    check_str("switch ternary case",
              run("var r=''; switch(2){case 1>0?2:3:r='yes';break;"
                  "default:r='no';} document.write(r);"), "yes");
    check_str("switch nullish case",
              run("var o=null; var r=''; switch(5){case o?.a??5:"
                  "r='yes';break;default:r='no';}"
                  "document.write(r);"), "yes");
    check_str("switch nested",
              run("var r=''; switch(1){case 1:switch(2){case 2:"
                  "r='inner';break;default:r='x';}break;"
                  "default:r='outer';} document.write(r);"), "inner");
    check_str("switch string with case word",
              run("var r=''; switch('case 1:'){case 'case 1:':"
                  "r='hit';break;default:r='d';}"
                  "document.write(r);"), "hit");
    check_str("break in for",
              run("var r=''; for(var i=0;i<10;i++){if(i==3)break;"
                  "r+=i;} document.write(r);"), "012");
    check_str("continue in for runs step",
              run("var r=''; for(var i=0;i<5;i++){if(i%2)continue;"
                  "r+=i;} document.write(r);"), "024");
    check_str("break in while",
              run("var i=0; while(1){i++; if(i>=4)break;}"
                  "document.write(i);"), "4");
    check_str("continue in while",
              run("var i=0; var r=''; while(i<5){i++;"
                  "if(i==3)continue; r+=i;} document.write(r);"),
              "1245");
    check_str("break nested loops inner only",
              run("var r=''; for(var i=0;i<3;i++){"
                  "for(var j=0;j<3;j++){if(j==1)break;r+=i+''+j+',';}}"
                  "document.write(r);"), "00,10,20,");
    check_str("break single stmt body",
              run("var r=''; for(var i=0;i<5;i++)"
                  "if(i<2)r+=i;else break; document.write(r);"), "01");

    /* do-while / try-catch-finally / throw (v1.15.28) */
    check_str("do while runs once",
              run("var i=10; var r=''; do{r+=i;i++;}while(i<3);"
                  "document.write(r+':'+i);"), "10:11");
    check_str("do while loops",
              run("var i=0; var r=''; do{r+=i;i++;}while(i<3);"
                  "document.write(r);"), "012");
    check_str("do while single stmt",
              run("var i=0; do i++; while(i<3);"
                  "document.write(i);"), "3");
    check_str("do while break continue",
              run("var i=0; var r=''; do{i++; if(i==2)continue;"
                  "if(i==4)break; r+=i;}while(i<10);"
                  "document.write(r);"), "13");
    check_str("do while no semicolon",
              run("var i=0; do{i++;}while(i<2) document.write(i);"),
              "2");
    check_str("try catch basic",
              run("var r=''; try{throw 'boom'; r+='x';}"
                  "catch(e){r+='caught:'+e;} r+='!';"
                  "document.write(r);"), "caught:boom!");
    check_str("try no throw skips catch",
              run("var r=''; try{r+='ok';}catch(e){r+='bad';}"
                  "document.write(r);"), "ok");
    check_str("catch optional binding",
              run("var r=''; try{throw 1;}catch{r='c';}"
                  "document.write(r);"), "c");
    check_str("throw number keeps type",
              run("var r=''; try{throw 42;}catch(e){r=e+1;}"
                  "document.write(r);"), "43");
    check_str("throw object",
              run("var r=''; try{throw {code:7,msg:'x'};}"
                  "catch(e){r=e.code+':'+e.msg;}"
                  "document.write(r);"), "7:x");
    check_str("throw new Error",
              run("var r=''; try{throw new Error('bad');}"
                  "catch(e){r=e.name+':'+e.message;}"
                  "document.write(r);"), "Error:bad");
    check_str("catch destructuring",
              run("var r=''; try{throw {message:'m'};}"
                  "catch({message}){r=message;}"
                  "document.write(r);"), "m");
    check_str("catch param shadows outer",
              run("var e='outer'; try{throw 'inner';}"
                  "catch(e){} document.write(e);"), "outer");
    check_str("finally runs on success",
              run("var r=''; try{r+='t';}finally{r+='f';}"
                  "document.write(r);"), "tf");
    check_str("finally runs on throw",
              run("var r=''; try{try{throw 'x';}finally{r+='f';}}"
                  "catch(e){r+='c'+e;} document.write(r);"), "fcx");
    check_str("finally after catch",
              run("var r=''; try{throw 1;}catch(e){r+='c';}"
                  "finally{r+='f';} document.write(r);"), "cf");
    check_str("rethrow",
              run("var r=''; try{try{throw 'a';}catch(e){"
                  "throw e+'b';}}catch(e2){r=e2;}"
                  "document.write(r);"), "ab");
    check_str("throw across function",
              run("function f(){throw 'deep';} var r='';"
                  "try{f(); r='x';}catch(e){r=e;}"
                  "document.write(r);"), "deep");
    check_str("finally on return",
              run("var r=''; function f(){try{return 'v';}"
                  "finally{r+='f';}} var v=f();"
                  "document.write(v+':'+r);"), "v:f");
    check_str("finally throw overrides return",
              run("var r=''; function f(){try{return 'v';}"
                  "finally{throw 'o';}}"
                  "try{f();}catch(e){r=e;} document.write(r);"),
              "o");
    check_str("break in try in loop",
              run("var r=''; for(var i=0;i<5;i++){"
                  "try{if(i==2)break; r+=i;}finally{r+='.';}}"
                  "document.write(r);"), "0.1..");
    check_str("continue in try in loop",
              run("var r=''; for(var i=0;i<4;i++){"
                  "try{if(i==2)continue; r+=i;}finally{r+='.';}}"
                  "document.write(r);"), "0.1..3.");
    check_str("uncaught throw stops script",
              run("var r='a'; throw 'x'; r='b';"
                  "document.write(r);"), "");
    check_str("try as if body with else",
              run("var r=''; if(1) try{throw 1;}catch(e){r='t';}"
                  "else r='e'; document.write(r);"), "t");
    check_str("do as if body with else",
              run("var i=0; var r=''; if(0) do{i++;}while(i<3);"
                  "else r='e'; document.write(r+':'+i);"), "e:0");

    /* spread in calls (v1.15.29) */
    check_str("spread call basic",
              run("function add(a,b,c){return a+b+c;}"
                  "var xs=[1,2,3]; document.write(add(...xs));"),
              "6");
    check_str("spread call mixed",
              run("function f(a,b,c,d){return a+','+b+','+c+','+d;}"
                  "document.write(f(0,...[1,2],3));"),
              "0,1,2,3");
    check_str("spread math max",
              run("var xs=[3,9,4,7];"
                  "document.write(Math.max(...xs)+':'+"
                  "Math.min(...xs));"),
              "9:3");
    check_str("math max many args",
              run("document.write(Math.max(1,5,2,8,3));"), "8");
    check_str("spread empty array",
              run("function f(...xs){return xs.length;}"
                  "document.write(f(...[])+':'+f(...[1,2]));"),
              "0:2");
    check_str("spread string chars",
              run("function f(a,b,c){return c+b+a;}"
                  "document.write(f(...'abc'));"),
              "cba");
    check_str("spread string utf8",
              run("function f(a,b){return b+a;}"
                  "document.write(f(...'\xe3\x81\x82\xe3\x81\x84'));"),
              "\xe3\x81\x84\xe3\x81\x82");
    check_str("spread into push",
              run("var a=[1]; var b=[2,3,4]; a.push(...b);"
                  "document.write(a.join(','));"),
              "1,2,3,4");
    check_str("spread arrow value call",
              run("var f=(a,b)=>a*b; var xs=[6,7];"
                  "document.write(f(...xs));"),
              "42");
    check_str("spread rest roundtrip",
              run("function sum(...xs){var t=0;"
                  "for(var i=0;i<xs.length;i++)t+=xs[i];return t;}"
                  "function wrap(...ys){return sum(...ys)*2;}"
                  "document.write(wrap(1,2,3,4));"),
              "20");
    /* element types are untracked: a numeric-looking element
     * acts as a number, like a[i] already did */
    check_str("spread numeric elements",
              run("function f(a,b){return a+b;}"
                  "document.write(f(...[5,3]));"),
              "8");
    check_str("nested call in return expr",
              run("function g(a,b){return a+b;}"
                  "function f(){return g(1,2)*2;}"
                  "document.write(f());"),
              "6");
    check_str("nested call return alone",
              run("function g(){return 'x';}"
                  "function f(){return g();}"
                  "document.write(f());"),
              "x");
    check_str("throw nested call value",
              run("function g(){return 'deep';} var r='';"
                  "try{throw g();}catch(e){r=e;}"
                  "document.write(r);"),
              "deep");
    check_str("spread trailing comma",
              run("function f(a,b){return a+b;}"
                  "document.write(f(...[1,2],));"),
              "3");
    check_str("spread method chain",
              run("var a=[1,2]; var b=a.concat(...[[3,4]]);"
                  "document.write(b.join(','));"),
              "1,2,3,4");
    check_str("spread new error",
              run("var parts=['oops']; var r='';"
                  "try{throw new Error(...parts);}"
                  "catch(e){r=e.message;} document.write(r);"),
              "oops");

    /* classes: constructor/methods/this write-back, fields,
     * get/set, static, extends/super, instanceof, expressions,
     * object-literal methods */
    check_str("class basic",
              run("class P{constructor(x){this.x=x;}"
                  "double(){return this.x*2;}}"
                  "var p=new P(21); document.write(p.double());"),
              "42");
    check_str("class this mutation",
              run("class C{constructor(){this.n=0;}"
                  "inc(){this.n++; return this;}}"
                  "var c=new C(); c.inc(); c.inc();"
                  "document.write(c.n);"),
              "2");
    check_str("class instances independent",
              run("class P{constructor(x){this.x=x;}}"
                  "var a=new P(1),b=new P(2); a.x=9;"
                  "document.write(a.x+','+b.x);"),
              "9,2");
    check_str("class fields",
              run("class F{x=3; y; z=this.x+1;"
                  "constructor(){this.y=4;}}"
                  "var f=new F();"
                  "document.write(f.x+','+f.y+','+f.z);"),
              "3,4,4");
    check_str("class field no semicolon",
              run("class F{\n x = 5\n y = 6\n}"
                  "var f=new F(); document.write(f.x+f.y);"),
              "11");
    check_str("class get set",
              run("class T{constructor(){this._c=100;}"
                  "get f(){return this._c*9/5+32;}"
                  "set f(v){this._c=(v-32)*5/9;}}"
                  "var t=new T(); var a=t.f; t.f=32;"
                  "document.write(a+','+t._c);"),
              "212,0");
    check_str("class static",
              run("class S{static count=0;"
                  "static make(){S.count++; return new S();}"
                  "static get twice(){return S.count*2;}}"
                  "var a=S.make(),b=S.make();"
                  "document.write(S.count+','+S.twice);"),
              "2,4");
    check_str("class static field assign",
              run("class S{static v=1;} S.v=7;"
                  "document.write(S.v);"),
              "7");
    check_str("class static block",
              run("class S{static v; static { S.v=3; }}"
                  "document.write(S.v);"),
              "3");
    check_str("class extends super",
              run("class A{constructor(x){this.x=x;}"
                  "who(){return 'A'+this.x;}}"
                  "class B extends A{constructor(x){super(x+1);"
                  "this.y=2;} who(){return super.who()+'B'+this.y;}}"
                  "var b=new B(10); document.write(b.who());"),
              "A11B2");
    check_str("class default derived ctor",
              run("class A{constructor(x){this.x=x;}}"
                  "class B extends A{}"
                  "document.write(new B(7).x);"),
              "7");
    check_str("class instanceof",
              run("class A{} class B extends A{} var b=new B();"
                  "document.write((b instanceof B)+','+"
                  "(b instanceof A)+','+(b instanceof Object));"),
              "true,true,false");
    check_str("class typeof and method value",
              run("class A{m(){return 1;}} var a=new A();"
                  "document.write(typeof A+','+typeof a.m);"),
              "function,function");
    check_str("class expression",
              run("var P=class{constructor(x){this.x=x;}};"
                  "var q=new P(5); document.write(q.x);"),
              "5");
    check_str("class anon expression extends",
              run("class A{hi(){return 'hi';}}"
                  "var B=class extends A{};"
                  "document.write(new B().hi());"),
              "hi");
    check_str("class new no parens",
              run("class A{constructor(){this.x=1;}}"
                  "var a=new A; document.write(a.x);"),
              "1");
    check_str("class chained new method",
              run("class A{constructor(x){this.x=x;}"
                  "get(){return this.x;}}"
                  "document.write(new A(8).get());"),
              "8");
    check_str("class keys hide tag",
              run("class A{constructor(){this.x=1;this.y=2;}}"
                  "var a=new A();"
                  "document.write(Object.keys(a).join(','));"),
              "x,y");
    check_str("class json",
              run("class A{constructor(){this.x=1;}}"
                  "document.write(JSON.stringify(new A()));"),
              "{\"x\":1}");
    check_str("class in operator",
              run("class A{m(){} get g(){return 1;}} var a=new A();"
                  "document.write(('m' in a)+','+('g' in a)+','+"
                  "('z' in a));"),
              "true,true,false");
    check_str("class method calls method",
              run("class A{constructor(){this.n=1;}"
                  "a(){return this.b()+1;} b(){return this.n;}}"
                  "document.write(new A().a());"),
              "2");
    check_str("class own prop shadows method",
              run("class A{m(){return 'proto';}} var a=new A();"
                  "a.m=function(){return 'own';};"
                  "document.write(a.m());"),
              "own");
    check_str("class compound assign setter",
              run("class A{constructor(){this._v=10;}"
                  "get v(){return this._v;}"
                  "set v(x){this._v=x;}}"
                  "var a=new A(); a.v+=5; a.v++;"
                  "document.write(a._v);"),
              "16");
    check_str("object method shorthand",
              run("var o={x:3,double(){return this.x*2;},"
                  "inc(){this.x++;}}; o.inc();"
                  "document.write(o.double()+','+o.x);"),
              "8,4");
    check_str("object get set literal",
              run("var o={_v:2,get v(){return this._v*10;},"
                  "set v(x){this._v=x;}}; o.v=5;"
                  "document.write(o.v);"),
              "50");
    check_str("class spread drops proto",
              run("class A{constructor(){this.x=1;} m(){return 2;}}"
                  "var a=new A(); var b={...a};"
                  "document.write(b.x+','+typeof b.m);"),
              "1,undefined");

    /* update URL: default, FS.DAT v5 round-trip, v4 compat,
     * corrupt URL falls back to keeping the current value */
    check_str("default url", g_update_url, UPDATE_URL_DEFAULT);
    fs_init();
    copy_bounded(g_update_url, sizeof(g_update_url),
                 "http://192.168.1.50:8080/manifest.txt");
    int len = fs_serialize();
    static u8 img[FS_SERIAL_CAP];
    memcpy(img, g_fs_serial, len);
    check_int("fs version", img[8] | (img[9] << 8), 5);
    copy_bounded(g_update_url, sizeof(g_update_url),
                 UPDATE_URL_DEFAULT);
    check_int("deserialize v5", fs_deserialize(img, len), 1);
    check_str("url roundtrip", g_update_url,
              "http://192.168.1.50:8080/manifest.txt");

    /* v4 image: strip the v5 block (header 66B, then 1B len + url) */
    int url_len = img[66];
    static u8 img4[FS_SERIAL_CAP];
    memcpy(img4, img, 66);
    img4[8] = 4;
    memcpy(img4 + 66, img + 66 + 1 + url_len,
           len - 66 - 1 - url_len);
    copy_bounded(g_update_url, sizeof(g_update_url),
                 UPDATE_URL_DEFAULT);
    check_int("deserialize v4",
              fs_deserialize(img4, len - 1 - url_len), 1);
    check_str("v4 keeps default", g_update_url, UPDATE_URL_DEFAULT);

    /* corrupt URL in v5 header: keep current, still loads */
    static u8 img_bad[FS_SERIAL_CAP];
    memcpy(img_bad, img, len);
    memcpy(img_bad + 67, "ftp://evil", 10);
    copy_bounded(g_update_url, sizeof(g_update_url),
                 UPDATE_URL_DEFAULT);
    check_int("deserialize bad url", fs_deserialize(img_bad, len), 1);
    check_str("bad url rejected", g_update_url, UPDATE_URL_DEFAULT);

    /* old LAN default saved in FS.DAT migrates to the new
     * https://update.massango.jp default; custom URLs kept */
    check_str("default is GitHub Releases", UPDATE_URL_DEFAULT,
              "https://github.com/massangoDa/MASSANGO-OS/releases/"
              "latest/download/manifest.txt");
    copy_bounded(g_update_url, sizeof(g_update_url),
                 UPDATE_URL_OLD_LAN);
    len = fs_serialize();
    memcpy(img, g_fs_serial, len);
    copy_bounded(g_update_url, sizeof(g_update_url),
                 UPDATE_URL_DEFAULT);
    check_int("deserialize old lan", fs_deserialize(img, len), 1);
    check_str("old lan migrated", g_update_url,
              UPDATE_URL_DEFAULT);

    /* deferred callbacks: DOMContentLoaded / onload / setTimeout
     * run after parsing, so JS-rendered text reaches the page */
    {
        const char *html =
            "<p>shell</p><script>"
            "document.addEventListener('DOMContentLoaded',"
            "function(){document.write('<p>dcl</p>');});"
            "function later(){document.getElementById('x')"
            ".textContent='onload';}"
            "window.onload = later;"
            "setTimeout(function(){document.write('<p>timer</p>');"
            "setTimeout(function(){"
            "document.write('<p>nested</p>');},0);},100);"
            "setTimeout(\"document.write('<p>strcode</p>')\",0);"
            "document.addEventListener('click',function(){"
            "document.write('<p>clicked</p>');});"
            "</script>";
        parse_html_page(html, "https://example.jp/", 0, 0);
        const char *want[5] = {"dcl", "onload", "timer",
                               "strcode", "nested"};
        for (int w = 0; w < 5; w++) {
            int f = 0;
            for (int i = 0; i < g_page_count; i++)
                if (strstr(g_page_lines[i], want[w]))
                    f = 1;
            char label[64];
            snprintf(label, sizeof(label), "deferred %s", want[w]);
            check_int(label, f, 1);
        }
        int clicked = 0;
        for (int i = 0; i < g_page_count; i++)
            if (strstr(g_page_lines[i], "clicked"))
                clicked = 1;
        check_int("click handler not fired", clicked, 0);
    }

    /* blank JS shell: uncaught error + skipped external scripts
     * are surfaced on the page instead of a silent blank */
    {
        parse_html_page(
            "<div id=\"app\"></div>"
            "<script src=\"/bundle.js\"></script>"
            "<script>throw new Error('boom');</script>",
            "https://example.jp/", 0, 0);
        int err = 0, ext = 0;
        for (int i = 0; i < g_page_count; i++) {
            if (strstr(g_page_lines[i], "boom"))
                err = 1;
            if (strstr(g_page_lines[i], "bundle") ||
                strstr(g_page_lines[i], "外部JS"))
                ext = 1;
        }
        check_int("js error surfaced", err, 1);
        check_int("external js noted", ext, 1);
        check_int("js error counted", g_js_error_count >= 1, 1);
    }

    printf(fails ? "FAILURES: %d\n" : "all ok\n", fails);
    return fails != 0;
}
