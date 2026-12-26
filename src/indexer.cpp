#include "indexer.hpp"
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <string>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace indexer {
namespace {
using Clock=std::chrono::steady_clock;
bool finished(pid_t child) {
    // Only operate on an unreaped direct child, never the system's scanner.
    int status;
    pid_t rc;
    do {rc=waitpid(child,&status,WNOHANG);} while(rc<0 && errno==EINTR);
    return rc!=0;
}

void dismiss(pid_t child) {
    if(finished(child)) return;
    kill(child,SIGTERM);
    for(int i=0;i<20;++i) {
        usleep(100000);
        if(finished(child)) return;
    }
    if(!finished(child)) {
        kill(child,SIGKILL);
        while(waitpid(child,nullptr,0)<0 && errno==EINTR) {}
    }
}

int supervise(const char* executable) {
    // The scanner may remain in the foreground after indexing.
    // Read its completion message through a private pipe, without saving book names.
    int stream[2];
    if(pipe(stream)) return 1;
    pid_t pid=fork();
    if(pid==0) {
        close(stream[0]);
        if(dup2(stream[1],STDOUT_FILENO)<0 || dup2(stream[1],STDERR_FILENO)<0) _exit(126);
        close(stream[1]);
        execl(executable,executable,static_cast<char*>(nullptr));
        _exit(127);
    }
    close(stream[1]);
    if(pid<0) {close(stream[0]);return 1;}
    pollfd input{stream[0],POLLIN,0};
    std::string tail;
    auto deadline=Clock::now()+std::chrono::seconds(90);
    bool complete=false;
    while(Clock::now()<deadline) {
        int ready=poll(&input,1,200);
        if(ready<0 && errno==EINTR) continue;
        if(ready<0) break;
        if(!ready) {
            if(finished(pid)) {close(stream[0]);return 0;}
            continue;
        }
        char buffer[4096];
        ssize_t size=read(stream[0],buffer,sizeof(buffer));
        if(size<0 && errno==EINTR) continue;
        if(size<=0) break;
        tail.append(buffer,size);
        if(tail.find("Scan finished")!=std::string::npos) {complete=true;break;}
        if(tail.size()>32) tail.erase(0,tail.size()-32);
    }
    close(stream[0]);
    dismiss(pid);
    return complete?0:1;
}
}

bool request() {
    // Re-exec before fork to avoid copying the InkView event thread and its locks.
    static std::vector<pid_t> workers;
    for(auto it=workers.begin();it!=workers.end();) {
        if(finished(*it)) it=workers.erase(it);
        else ++it;
    }
    char name[]="BookFinder.app", option[]="--index-books";
    char* args[]={name,option,nullptr};
    pid_t worker;
    if(posix_spawn(&worker,"/proc/self/exe",nullptr,nullptr,args,environ)) return false;
    workers.push_back(worker);
    return true;
}

int run() {
    // This mode runs before the GUI or the network stack is initialized.
    setsid();
    signal(SIGCHLD,SIG_DFL);
    signal(SIGTERM,SIG_DFL);
    sigset_t empty;
    sigemptyset(&empty);
    sigprocmask(SIG_SETMASK,&empty,nullptr);
    DIR* fds=opendir("/proc/self/fd");
    if(!fds) return 1;
    while(auto e=readdir(fds)) {
        if(e->d_name[0]=='.') continue;
        int fd=atoi(e->d_name);
        if(fd!=dirfd(fds)) close(fd);
    }
    closedir(fds);
    if(open("/dev/null",O_RDWR)!=0 || dup(0)!=1 || dup(0)!=2) return 1;
#ifdef INDEXER_TEST
    const char* scanner="./build/test-scanner";
    const char* lockPath="build/test-index.lock";
#else
    const char* scanner=access("/ebrmain/bin/scanner.app",X_OK)==0
        ?"/ebrmain/bin/scanner.app":"/ebrmain/cramfs/bin/scanner.app";
    const char* lockPath="/tmp/BookFinder-index.lock";
#endif
    int lock=open(lockPath,O_CREAT|O_RDWR|O_CLOEXEC,0600);
    if(lock<0 || flock(lock,LOCK_EX)) return 1;
    usleep(400000);
    int rc=supervise(scanner);
    close(lock);
    return rc;
}
}
