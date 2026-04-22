struct stat;
struct rtcdate;

//vlist 구조체 정의
struct vlist{
  int pid; //소유 프로세스 PID
  uint va_page; //가상주소 페이지
  uint16_t flags; //플래그 스냅샷
};

#define MAX_VLIST_ENTRIES 16 //vlist 최대 엔트리 개수 매크로 정의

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
int vtop(void*, uint32_t*, uint16_t*);
int phys2virt(uint, struct vlist*, int);
int test_chain(void);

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
