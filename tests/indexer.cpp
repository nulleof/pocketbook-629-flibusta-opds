#include "indexer.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc,char** argv) {
    if(argc==1) {
        // Simulate a scanner that prints its marker in pieces and retains focus.
        fputs("Scanned 4 books\nScan fin",stdout);
        fflush(stdout);
        usleep(30000);
        fputs("ished\n",stdout);
        fflush(stdout);
        sleep(5);
        return 2;
    }
    if(!strcmp(argv[1],"--index-books")) return indexer::run();
    assert(!strcmp(argv[1],"--check"));
    assert(indexer::request());
    int status=0;
    assert(waitpid(-1,&status,0)>0 && WIFEXITED(status) && WEXITSTATUS(status)==0);
    puts("Library scanner handoff OK");
}
