#include "types.h"
#include "stat.h"
#include "user.h"

int
main(int argc, char *argv[])
{
  int snap_id; //인자로 받을 스냅샷 ID
  
  //인자 검사
  if(argc != 2){
    printf(2, "Usage: snap_rollback <snapshot_id>\n");
    exit();
  }

  snap_id = atoi(argv[1]); //인자 정수로 변환

  // snapshot_rollback() 시스템 콜 호출
  if(snapshot_rollback(snap_id) < 0) 
    printf(2, "snap_rollback: failed to rollback to snapshot %d\n", snap_id);

  exit();
}
