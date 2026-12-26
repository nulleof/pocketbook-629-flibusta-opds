#include "http.hpp"
#include <curl/curl.h>
#include <memory>

namespace opds {
void initNetwork() {
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
        throw Failure("Не удалось запустить сетевую службу.");
}
namespace {
struct Receiver {
    Progress& progress;
    FILE* file;
    string body;
    size_t left;
};
size_t receive(char* data, size_t size, size_t count, void* context) {
    auto& r = *static_cast<Receiver*>(context);
    size_t n = count*size;
    if (n>r.left || r.progress.cancel) return 0;
    r.left -= n;
    if (r.file) {
        size_t written=fwrite(data,1,n,r.file);
        r.progress.bytes+=static_cast<unsigned>(written);
        return written;
    }
    try { r.body.append(data,n); } catch (...) { return 0; }
    return n;
}
int tick(void* ctx, curl_off_t total, curl_off_t, curl_off_t, curl_off_t) {
    auto& p = *static_cast<Progress*>(ctx);
    p.total=total>0 && total<=(96<<20)?static_cast<unsigned>(total):0;
    return p.cancel ? 1 : 0;
}
}
string get(const string& path, Progress& p, FILE* file) {
    if (path.compare(0, file ? 3 : 6, file ? "/b/" : "/opds/") != 0)
        throw Failure("Неверная ссылка в каталоге.");
    std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> c(curl_easy_init(),curl_easy_cleanup);
    if (!c) throw Failure("Недостаточно памяти.");
    auto h = c.get();
    Receiver r{p,file,{},file ? 96u<<20 : 6u<<20};
    const string url = "https://flibusta.is"+path;
    curl_easy_setopt(h,CURLOPT_URL,url.c_str());
    curl_easy_setopt(h,CURLOPT_USERAGENT,"PocketBook-OPDS/1.0");
    curl_easy_setopt(h,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(h,CURLOPT_CONNECTTIMEOUT,15L);
    // Keep the advertised size and written bytes comparable for book files.
    if(!file) curl_easy_setopt(h,CURLOPT_ACCEPT_ENCODING,"");
    curl_easy_setopt(h,CURLOPT_TIMEOUT,file?180L:(path.find("/alphabet")!=string::npos?15L:35L));
    curl_easy_setopt(h,CURLOPT_LOW_SPEED_LIMIT,64L);
    // The catalog may generate an EPUB on demand before sending the first byte.
    curl_easy_setopt(h,CURLOPT_LOW_SPEED_TIME,file?75L:25L);
    curl_easy_setopt(h,CURLOPT_FOLLOWLOCATION,1L);
    curl_easy_setopt(h,CURLOPT_MAXREDIRS,4L);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(h,CURLOPT_REDIR_PROTOCOLS_STR,"https");
#else
    curl_easy_setopt(h,CURLOPT_REDIR_PROTOCOLS,long(CURLPROTO_HTTPS));
#endif
#ifdef ARM_TEST
    curl_easy_setopt(h,CURLOPT_CAINFO,"build/applications/BookFinder/ca.pem");
#elif defined(POCKETBOOK)
    curl_easy_setopt(h,CURLOPT_CAINFO,"/mnt/ext1/applications/BookFinder/ca.pem");
#endif
    curl_easy_setopt(h,CURLOPT_FAILONERROR,1L);
    curl_easy_setopt(h,CURLOPT_WRITEFUNCTION,receive);
    curl_easy_setopt(h,CURLOPT_WRITEDATA,&r);
    curl_easy_setopt(h,CURLOPT_XFERINFOFUNCTION,tick);
    curl_easy_setopt(h,CURLOPT_XFERINFODATA,&p);
    curl_easy_setopt(h,CURLOPT_NOPROGRESS,0L);
    auto err=curl_easy_perform(h);
    long code=0;
    curl_easy_getinfo(h,CURLINFO_RESPONSE_CODE,&code);
#if !defined(POCKETBOOK) || defined(ARM_TEST)
    if(err!=CURLE_OK) fprintf(stderr,"curl: %s (%ld)\n",curl_easy_strerror(err),code);
#endif
    if (p.cancel) throw Failure("Загрузка отменена.");
    if (err==CURLE_WRITE_ERROR) throw Failure("Не удалось сохранить данные. Проверьте свободное место.");
    if (err==CURLE_PEER_FAILED_VERIFICATION || err==CURLE_SSL_CACERT_BADFILE)
        throw Failure("Не удалось проверить сертификат. Проверьте дату и время.");
    if (code==404 || code==410) throw Failure("Файл недоступен в каталоге.",true);
    if (code>=400) throw Failure("Каталог не ответил. Попробуйте позже ("+std::to_string(code)+").",
                                 file && (code==502 || code==503 || code==504));
    if (err!=CURLE_OK || code!=200)
        throw Failure("Нет ответа от каталога. Проверьте Wi-Fi и попробуйте ещё раз.");
    return r.body;
}
}
