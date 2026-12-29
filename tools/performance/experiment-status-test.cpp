// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../overlay/kernel/ipa_experiment.h"
#include <cassert>
#include <sys/wait.h>
#include <cstdio>
int main(){
 char path[]="/tmp/ipa-experiment-XXXXXX";
 int fd=mkstemp(path); assert(fd>=0); assert(ftruncate(fd,64)==0); close(fd);
 setenv("IPA_EXPERIMENT_STATUS",path,1); ipa_experiment::init(); assert(ipa_experiment::status);
 pid_t child=fork(); assert(child>=0);
 if(!child){for(int i=0;i<10000;i++)ipa_experiment::mark(3,4);_exit(0);}
 for(int i=0;i<10000;i++)ipa_experiment::mark(3,3);
 int result=0;assert(waitpid(child,&result,0)==child && WEXITSTATUS(result)==0);
 assert(ipa_experiment::status[3]==7);
 char next[]="/tmp/ipa-experiment-new-XXXXXX";
 fd=mkstemp(next);assert(fd>=0);assert(ftruncate(fd,64)==0);close(fd);
 assert(rename(next,path)==0);
 ipa_experiment::mark(3,8); // stale publisher cannot modify new boot
 ipa_experiment::init();assert(ipa_experiment::status[3]==0);
 unlink(path);
 puts("shared outcome failure precedence and stale inode isolation passed");
}
