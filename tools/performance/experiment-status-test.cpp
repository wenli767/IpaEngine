// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../overlay/kernel/ipa_experiment.h"
#include <cassert>
#include <sys/wait.h>
#include <cstdio>
int main(){
 using namespace ipa_experiment;
 char path[]="/tmp/ipa-experiment-XXXXXX";
 int fd=mkstemp(path); assert(fd>=0); assert(ftruncate(fd,kBytes)==0); close(fd);
 setenv("IPA_EXPERIMENT_STATUS",path,1); assert(init()); assert(status);
 pid_t child=fork(); assert(child>=0);
 if(!child){for(int i=0;i<10000;i++)mark(3,5|kNoIsland);_exit(0);}
 for(int i=0;i<10000;i++)mark(3,3);
 int result=0;assert(waitpid(child,&result,0)==child && WEXITSTATUS(result)==0);
 assert(status[3].flags==(7|kNoIsland));
 assert(status[3].attempted==20000 && status[3].activated==10000 && status[3].failed==10000);
 mark(2,8);
 assert(status[2].flags==8 && status[2].attempted==0 && status[2].failed==0);
 char next[]="/tmp/ipa-experiment-new-XXXXXX";
 fd=mkstemp(next);assert(fd>=0);assert(ftruncate(fd,kBytes)==0);close(fd);
 assert(unlink(path)==0);
 mark(3,8); // old mapping remains isolated
 assert(!init()); // delayed old process cannot attach to a new boot
 setenv("IPA_EXPERIMENT_STATUS",next,1);
 assert(init());assert(status[3].flags==0 && status[3].attempted==0);
 assert(unlink(next)==0);
 puts("shared outcome counts, failure precedence and stale boot isolation passed");
}
