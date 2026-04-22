#include "types.h"
#include "stat.h"
#include "user.h"
#include "fcntl.h"

int
main(int argc, char *argv[])
{
  int fd = open("/snapshot", O_RDONLY);
  // snapshot 디렉토리 존재하지 않을시 생성
  if(fd < 0){
    if(mkdir("/snapshot") < 0){
      printf(2, "snap_create: failed to create /snapshot directory\n");
      exit();
    }
  }
  else{
    close(fd);
  }
  // snapshot_create() 시스템 콜 호출
  if(snapshot_create() < 0){
    printf(2, "snap_create: failed to create snapshot\n");
    exit();
  }
  exit();
}
