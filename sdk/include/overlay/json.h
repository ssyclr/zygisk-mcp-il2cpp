#pragma once
// Bounded, exception-free JSON for UI descriptors and local command results.
#include "protocol.h"
#include <cctype>
#include <map>
#include <vector>

namespace OverlayJson {
struct Value {
    enum Kind { Null, Bool, Number, String, Array, Object } kind = Null;
    bool flag = false;
    double number = 0;
    std::string string;
    std::vector<Value> items;
    std::map<std::string, Value> members;
    const Value& operator[](const std::string& key) const {
        static const Value empty;
        auto it = members.find(key); return it == members.end() ? empty : it->second;
    }
    std::string str(const std::string& fallback = {}) const { return kind == String ? string : fallback; }
    double num(double fallback = 0) const { return kind == Number ? number : fallback; }
    bool boolean(bool fallback = false) const { return kind == Bool ? flag : fallback; }
    bool has(const std::string& key) const { return members.count(key) != 0; }
};
inline void utf8(std::string& out, uint32_t c) {
    if(c < 0x80) out += char(c);
    else if(c < 0x800) { out += char(0xc0|(c>>6)); out += char(0x80|(c&63)); }
    else if(c < 0x10000) { out += char(0xe0|(c>>12)); out += char(0x80|((c>>6)&63)); out += char(0x80|(c&63)); }
    else { out += char(0xf0|(c>>18)); out += char(0x80|((c>>12)&63)); out += char(0x80|((c>>6)&63)); out += char(0x80|(c&63)); }
}
struct Limits { size_t bytes=512*1024,nodes=32768; int depth=16; };
// Results contain an envelope and nested metadata; descriptor limits remain strict.
inline Limits responseLimits() { return {1024*1024,131072,32}; }
class Parser {
    const std::string& s;
    Limits limits;
    const char* failure="INVALID_JSON";
    size_t at = 0, nodes = 0;
    void space() { while(at < s.size() && (s[at]==' '||s[at]=='\r'||s[at]=='\n'||s[at]=='\t')) ++at; }
    bool hex4(uint32_t& c) {
        c=0; if(at+4>s.size()) return false;
        for(int i=0;i<4;++i) { int n=OverlayProtocol::nibble(s[at++]); if(n<0) return false; c=(c<<4)|n; } return true;
    }
    bool quoted(std::string& out) {
        if(at>=s.size()||s[at++]!='"') return false;
        while(at<s.size()) {
            unsigned char c=s[at++]; if(c=='"') return true; if(c<32) return false;
            if(c!='\\') { out+=char(c); continue; }
            if(at==s.size()) return false;
            switch(s[at++]) {
                case '"': out+='"'; break; case '\\': out+='\\'; break; case '/': out+='/'; break;
                case 'n': out+='\n'; break; case 'r': out+='\r'; break; case 't': out+='\t'; break;
                case 'b': out+='\b'; break; case 'f': out+='\f'; break;
                case 'u': {
                    uint32_t n; if(!hex4(n)) return false;
                    if(n>=0xd800&&n<=0xdbff) {
                        if(at+2>s.size()||s[at++]!='\\'||s[at++]!='u') return false;
                        uint32_t low; if(!hex4(low)||low<0xdc00||low>0xdfff) return false;
                        n=0x10000+((n-0xd800)<<10)+low-0xdc00;
                    } else if(n>=0xdc00&&n<=0xdfff) return false;
                    utf8(out,n); break;
                }
                default: return false;
            }
        }
        return false;
    }
    bool read(Value& v, int depth) {
        space();
        if(depth>limits.depth) { failure="JSON_DEPTH_LIMIT"; return false; }
        if(++nodes>limits.nodes) { failure="JSON_NODE_LIMIT"; return false; }
        if(at==s.size()) return false;
        char c=s[at];
        if(c=='"') { v.kind=Value::String; return quoted(v.string); }
        if(c=='{'||c=='[') {
            ++at; const char end=c=='{'?'}':']'; v.kind=c=='{'?Value::Object:Value::Array;
            space(); if(at<s.size()&&s[at]==end) { ++at; return true; }
            while(at<s.size()) {
                Value child; std::string key;
                if(c=='{') { space(); if(!quoted(key)||v.members.count(key)) return false; space(); if(at==s.size()||s[at++]!=':') return false; }
                if(!read(child,depth+1)) return false;
                if(c=='{') v.members.emplace(std::move(key),std::move(child)); else v.items.push_back(std::move(child));
                space(); if(at==s.size()) return false;
                if(s[at]==end) { ++at; return true; }
                if(s[at++]!=',') return false;
            }
            return false;
        }
        for(const auto& literal : {std::string("true"),std::string("false"),std::string("null")}) {
            if(s.compare(at,literal.size(),literal)==0) { at+=literal.size(); v.kind=literal=="null"?Value::Null:Value::Bool; v.flag=literal=="true"; return true; }
        }
        const size_t start=at;
        if(s[at]=='-') ++at;
        if(at==s.size()) return false;
        if(s[at]=='0') ++at;
        else { if(s[at]<'1'||s[at]>'9') return false; while(at<s.size()&&std::isdigit(static_cast<unsigned char>(s[at]))) ++at; }
        if(at<s.size()&&s[at]=='.') { ++at; size_t n=at; while(at<s.size()&&std::isdigit(static_cast<unsigned char>(s[at]))) ++at; if(n==at) return false; }
        if(at<s.size()&&(s[at]=='e'||s[at]=='E')) {
            ++at; if(at<s.size()&&(s[at]=='+'||s[at]=='-')) ++at;
            size_t n=at; while(at<s.size()&&std::isdigit(static_cast<unsigned char>(s[at]))) ++at; if(n==at) return false;
        }
        char* tail=nullptr; errno=0; const auto token=s.substr(start,at-start);
        v.number=std::strtod(token.c_str(),&tail); v.kind=Value::Number;
        return (errno==0||errno==ERANGE)&&tail&&!*tail&&std::isfinite(v.number);
    }
public:
    explicit Parser(const std::string& text,Limits cap={}):s(text),limits(cap) {}
    bool parse(Value& out) {
        out={}; if(s.size()>limits.bytes) { failure="JSON_BYTE_LIMIT"; return false; }
        if(!read(out,0)) return false; space(); return at==s.size();
    }
    std::string diagnostic() const { return std::string(failure)+":byte="+std::to_string(at)+",bytes="+std::to_string(s.size()); }
};
inline bool parse(const std::string& s, Value& out) { return Parser(s).parse(out); }
inline bool parseResponse(const std::string& s,Value& out,std::string& error) {
    Parser parser(s,responseLimits());
    if(parser.parse(out)) return true;
    error=parser.diagnostic(); out={}; return false;
}
inline std::string dump(const Value& v) {
    using OverlayProtocol::quote;
    if(v.kind==Value::String) return quote(v.string);
    if(v.kind==Value::Bool) return v.flag?"true":"false";
    if(v.kind==Value::Number) {
        // JSON has no NaN/infinity literals. Preserve their meaning as text.
        if(!std::isfinite(v.number)) return quote(std::isnan(v.number)?"NaN":v.number<0?"-Infinity":"Infinity");
        char buf[48]; std::snprintf(buf,sizeof(buf),"%.17g",v.number); return buf;
    }
    if(v.kind==Value::Null) return "null";
    std::string out=v.kind==Value::Array?"[":"{"; bool first=true;
    if(v.kind==Value::Array) for(const auto& item:v.items) { if(!first) out+=','; first=false; out+=dump(item); }
    else for(const auto& item:v.members) { if(!first) out+=','; first=false; out+=quote(item.first)+":"+dump(item.second); }
    return out+(v.kind==Value::Array?"]":"}");
}
inline Value string(const std::string& s) { Value v; v.kind=Value::String; v.string=s; return v; }
inline Value number(double n) { Value v; v.kind=Value::Number; v.number=n; return v; }
inline Value boolean(bool b) { Value v; v.kind=Value::Bool; v.flag=b; return v; }
}
