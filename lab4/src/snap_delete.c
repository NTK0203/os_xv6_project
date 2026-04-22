#include "types.h"
#include "stat.h"
#include "user.h"

int
main(int argc, char *argv[])
{
  int snap_id; //인자로 받을 스냅샷 ID
  
  //인자 검사
  if(argc != 2){
    printf(2, "Usage: snap_delete <snapshot_id>\n");
    exit();
  }

  snap_id = atoi(argv[1]); //문자열 인자 정수로 변환

  // snapshot_delete() 시스템 콜 호출
  if(snapshot_delete(snap_id) < 0)
    printf(2, "snap_delete: failed to delete snapshot %d\n", snap_id);
  
  exit();
}
