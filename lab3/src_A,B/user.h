struct stat;
struct rtcdate;
struct physframe_info{ //유저공간에서 사용할 물리프레임 정보 구조체 정의
  uint frame_index; //물리 프레임 번호
  int allocated; //1이면 할당됨, 0이면 free 상태
  int pid; //소유 프로세스 PID (커널 전용은 -1)
  uint start_tick; //이 프레임을 현재 PID가 사용 시작한 tick
};

#define PFNNUM 60000 //최대 프레임 테이블 크기 매크로 정의

// system calls
int fork(void);
int exit(void) __attribute__((noreturn));
int wait(void);
int pipe(int*);
int write(int, const void*, int);
int read(int, void*, int);
int close(int);
int kill(int);
int exec(char*, char**);
int open(const char*, int);
int mknod(const char*, short, short);
int unlink(const char*);
int fstat(int fd, struct stat*);
int link(const char*, const char*);
int mkdir(const char*);
int chdir(const char*);
int dup(int);
int getpid(void);
char* sbrk(int);
int sleep(int);
int uptime(void);
//유저 공간에서 사용할 시스템콜 함수 선언
int dump_physmem_info(void *addr, int max_entries);

// ulib.c
int stat(const char*, struct stat*);
char* strcpy(char*, const char*);
void *memmove(void*, const void*, int);
char* strchr(const char*, char c);
int strcmp(const char*, const char*);
void printf(int, const char*, ...);
char* gets(char*, int max);
uint strlen(const char*);
void* memset(void*, int, uint);
void* malloc(uint);
void free(void*);
int atoi(const char*);
