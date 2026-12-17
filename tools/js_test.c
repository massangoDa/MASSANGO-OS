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
    check_str("default is update.massango.jp", UPDATE_URL_DEFAULT,
              "https://update.massango.jp/manifest.txt");
    copy_bounded(g_update_url, sizeof(g_update_url),
                 UPDATE_URL_OLD_LAN);
    len = fs_serialize();
    memcpy(img, g_fs_serial, len);
    copy_bounded(g_update_url, sizeof(g_update_url),
                 UPDATE_URL_DEFAULT);
    check_int("deserialize old lan", fs_deserialize(img, len), 1);
    check_str("old lan migrated", g_update_url,
              UPDATE_URL_DEFAULT);

    printf(fails ? "FAILURES: %d\n" : "all ok\n", fails);
    return fails != 0;
}
