// File system implementation.  Five layers:
//   + Blocks: allocator for raw disk blocks.
//   + Log: crash recovery for multi-step updates.
//   + Files: inode allocator, reading, writing, metadata.
//   + Directories: inode with special contents (list of other inodes!)
//   + Names: paths like /usr/rtm/xv6/fs.c for convenient naming.
//
// This file contains the low-level file system manipulation
// routines.  The (higher-level) system call implementations
// are in sysfile.c.

#include "types.h"
#include "defs.h"
#include "param.h"
#include "stat.h"
#include "mmu.h"
#include "proc.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "buf.h"
#include "file.h"

#define min(a, b) ((a) < (b) ? (a) : (b))

#define REFS_PER_BLOCK (BSIZE / sizeof(ushort)) //블록 하나당 refcount 개수

static void itrunc(struct inode*);
// there should be one superblock per disk device, but we run with
// only one device
struct superblock sb; 

//bno의 refcount를 읽는 함수, refcount값 리턴
static ushort
get_ref(uint bno)
{
  struct buf *bp; //버퍼 구조체 포인터 변수
  ushort ref; //refcount 값을 담을 변수

  uint rblock = sb.refstart + (bno/REFS_PER_BLOCK); //bno의 refblock 인덱스를 계산하여 영역 시작 주소와 더함.

  uint roff = bno % REFS_PER_BLOCK; //나머지 연산으로 refcount 블록 오프셋 찾기

  //버퍼에 블록을 읽어와서 refcount를 읽고 해제
  bp = bread(ROOTDEV, rblock);
  ref = ((ushort*)bp->data)[roff];
  brelse(bp);

  return ref;
}

//refcount 값을 쓰는 함수, bno와 count값 위치를 통해 refcount를 씀.
static void
set_ref(uint bno, ushort count)
{
  struct buf *bp; //버퍼 구조체 포인터 변수
  uint rblock = sb.refstart + (bno/REFS_PER_BLOCK); //bno의 refblock 인덱스를 계산하여 영역 시작 주소와 더함.
  uint roff = bno % REFS_PER_BLOCK; //나머지 연산으로 refcount 블록 오프셋 찾기

  //버퍼에 블록을 읽어와서 refcount를 쓰고 해제
  bp = bread(ROOTDEV, rblock);
  ((ushort*)bp->data)[roff] = count;
  log_write(bp);
  brelse(bp);
}

// Read the super block.
void
readsb(int dev, struct superblock *sb)
{
  struct buf *bp;

  bp = bread(dev, 1);
  memmove(sb, bp->data, sizeof(*sb));
  brelse(bp);
}

// Zero a block.
static void
bzero(int dev, int bno)
{
  struct buf *bp;

  bp = bread(dev, bno);
  memset(bp->data, 0, BSIZE);
  log_write(bp);
  brelse(bp);
}

// Blocks.

// Allocate a zeroed disk block.
static uint
balloc(uint dev)
{
  int b, bi, m;
  struct buf *bp;

  bp = 0;
  for(b = 0; b < sb.size; b += BPB){
    bp = bread(dev, BBLOCK(b, sb));
    for(bi = 0; bi < BPB && b + bi < sb.size; bi++){
      m = 1 << (bi % 8);
      if((bp->data[bi/8] & m) == 0){  // Is block free?

        bp->data[bi/8] |= m; //블록에 사용중을 표시
        log_write(bp);
        brelse(bp);

        set_ref(b + bi, 1); //새 할당된 블록에 refcount 1로 설정

        return b + bi;
      }
    }
    brelse(bp);
  }
  panic("balloc: out of blocks");
}

// Free a disk block.
static void
bfree(int dev, uint b)
{
  struct buf *bp;
  int bi, m;
  ushort ref; //refcount 값 변수
  
  ref = get_ref(b); //refcount 값 읽어오기
  
  //비정상 ref값 패닉
  if(ref < 1)
    panic("bfree: refcount is not nomal");
  
  //ref를 1 감소시켜서 쓰기
  ref--;
  set_ref(b, ref);
  
  //refcount가 0일때만 비트맵 clear 작업
  if(ref == 0){
    bp = bread(dev, BBLOCK(b, sb));
    bi = b % BPB;
    m = 1 << (bi % 8);
    if((bp->data[bi/8] & m) == 0)
      panic("freeing free block");
    bp->data[bi/8] &= ~m;
    log_write(bp);
    brelse(bp);
    
    bzero(dev, b); //블록 0 초기화
  }
}

// Inodes.
//
// An inode describes a single unnamed file.
// The inode disk structure holds metadata: the file's type,
// its size, the number of links referring to it, and the
// list of blocks holding the file's content.
//
// The inodes are laid out sequentially on disk at
// sb.startinode. Each inode has a number, indicating its
// position on the disk.
//
// The kernel keeps a cache of in-use inodes in memory
// to provide a place for synchronizing access
// to inodes used by multiple processes. The cached
// inodes include book-keeping information that is
// not stored on disk: ip->ref and ip->valid.
//
// An inode and its in-memory representation go through a
// sequence of states before they can be used by the
// rest of the file system code.
//
// * Allocation: an inode is allocated if its type (on disk)
//   is non-zero. ialloc() allocates, and iput() frees if
//   the reference and link counts have fallen to zero.
//
// * Referencing in cache: an entry in the inode cache
//   is free if ip->ref is zero. Otherwise ip->ref tracks
//   the number of in-memory pointers to the entry (open
//   files and current directories). iget() finds or
//   creates a cache entry and increments its ref; iput()
//   decrements ref.
//
// * Valid: the information (type, size, &c) in an inode
//   cache entry is only correct when ip->valid is 1.
//   ilock() reads the inode from
//   the disk and sets ip->valid, while iput() clears
//   ip->valid if ip->ref has fallen to zero.
//
// * Locked: file system code may only examine and modify
//   the information in an inode and its content if it
//   has first locked the inode.
//
// Thus a typical sequence is:
//   ip = iget(dev, inum)
//   ilock(ip)
//   ... examine and modify ip->xxx ...
//   iunlock(ip)
//   iput(ip)
//
// ilock() is separate from iget() so that system calls can
// get a long-term reference to an inode (as for an open file)
// and only lock it for short periods (e.g., in read()).
// The separation also helps avoid deadlock and races during
// pathname lookup. iget() increments ip->ref so that the inode
// stays cached and pointers to it remain valid.
//
// Many internal file system functions expect the caller to
// have locked the inodes involved; this lets callers create
// multi-step atomic operations.
//
// The icache.lock spin-lock protects the allocation of icache
// entries. Since ip->ref indicates whether an entry is free,
// and ip->dev and ip->inum indicate which i-node an entry
// holds, one must hold icache.lock while using any of those fields.
//
// An ip->lock sleep-lock protects all ip-> fields other than ref,
// dev, and inum.  One must hold ip->lock in order to
// read or write that inode's ip->valid, ip->size, ip->type, &c.

struct {
  struct spinlock lock;
  struct inode inode[NINODE];
} icache;

void
iinit(int dev)
{
  int i = 0;
  
  initlock(&icache.lock, "icache");
  for(i = 0; i < NINODE; i++) {
    initsleeplock(&icache.inode[i].lock, "inode");
  }

  readsb(dev, &sb);
  cprintf("sb: size %d nblocks %d ninodes %d nlog %d logstart %d\
 inodestart %d bmap start %d\n", sb.size, sb.nblocks,
          sb.ninodes, sb.nlog, sb.logstart, sb.inodestart,
          sb.bmapstart);
}

static struct inode* iget(uint dev, uint inum);

//PAGEBREAK!
// Allocate an inode on device dev.
// Mark it as allocated by  giving it type type.
// Returns an unlocked but allocated and referenced inode.
struct inode*
ialloc(uint dev, short type)
{
  int inum;
  struct buf *bp;
  struct dinode *dip;

  for(inum = 1; inum < sb.ninodes; inum++){
    bp = bread(dev, IBLOCK(inum, sb));
    dip = (struct dinode*)bp->data + inum%IPB;
    if(dip->type == 0){  // a free inode
      memset(dip, 0, sizeof(*dip));
      dip->type = type;
      log_write(bp);   // mark it allocated on the disk
      brelse(bp);
      return iget(dev, inum);
    }
    brelse(bp);
  }
  panic("ialloc: no inodes");
}

// Copy a modified in-memory inode to disk.
// Must be called after every change to an ip->xxx field
// that lives on disk, since i-node cache is write-through.
// Caller must hold ip->lock.
void
iupdate(struct inode *ip)
{
  struct buf *bp;
  struct dinode *dip;

  bp = bread(ip->dev, IBLOCK(ip->inum, sb));
  dip = (struct dinode*)bp->data + ip->inum%IPB;
  dip->type = ip->type;
  dip->major = ip->major;
  dip->minor = ip->minor;
  dip->nlink = ip->nlink;
  dip->size = ip->size;
  memmove(dip->addrs, ip->addrs, sizeof(ip->addrs));
  log_write(bp);
  brelse(bp);
}

// Find the inode with number inum on device dev
// and return the in-memory copy. Does not lock
// the inode and does not read it from disk.
static struct inode*
iget(uint dev, uint inum)
{
  struct inode *ip, *empty;

  acquire(&icache.lock);

  // Is the inode already cached?
  empty = 0;
  for(ip = &icache.inode[0]; ip < &icache.inode[NINODE]; ip++){
    if(ip->ref > 0 && ip->dev == dev && ip->inum == inum){
      ip->ref++;
      release(&icache.lock);
      return ip;
    }
    if(empty == 0 && ip->ref == 0)    // Remember empty slot.
      empty = ip;
  }

  // Recycle an inode cache entry.
  if(empty == 0)
    panic("iget: no inodes");

  ip = empty;
  ip->dev = dev;
  ip->inum = inum;
  ip->ref = 1;
  ip->valid = 0;
  release(&icache.lock);

  return ip;
}

// Increment reference count for ip.
// Returns ip to enable ip = idup(ip1) idiom.
struct inode*
idup(struct inode *ip)
{
  acquire(&icache.lock);
  ip->ref++;
  release(&icache.lock);
  return ip;
}

// Lock the given inode.
// Reads the inode from disk if necessary.
void
ilock(struct inode *ip)
{
  struct buf *bp;
  struct dinode *dip;

  if(ip == 0 || ip->ref < 1)
    panic("ilock");

  acquiresleep(&ip->lock);

  if(ip->valid == 0){
    bp = bread(ip->dev, IBLOCK(ip->inum, sb));
    dip = (struct dinode*)bp->data + ip->inum%IPB;
    ip->type = dip->type;
    ip->major = dip->major;
    ip->minor = dip->minor;
    ip->nlink = dip->nlink;
    ip->size = dip->size;
    memmove(ip->addrs, dip->addrs, sizeof(ip->addrs));
    brelse(bp);
    ip->valid = 1;
    if(ip->type == 0)
      panic("ilock: no type");
  }
}

// Unlock the given inode.
void
iunlock(struct inode *ip)
{
  if(ip == 0 || !holdingsleep(&ip->lock) || ip->ref < 1)
    panic("iunlock");

  releasesleep(&ip->lock);
}

// Drop a reference to an in-memory inode.
// If that was the last reference, the inode cache entry can
// be recycled.
// If that was the last reference and the inode has no links
// to it, free the inode (and its content) on disk.
// All calls to iput() must be inside a transaction in
// case it has to free the inode.
void
iput(struct inode *ip)
{
  acquiresleep(&ip->lock);
  if(ip->valid && ip->nlink == 0){
    acquire(&icache.lock);
    int r = ip->ref;
    release(&icache.lock);
    if(r == 1){
      // inode has no links and no other references: truncate and free.
      itrunc(ip);
      ip->type = 0;
      iupdate(ip);
      ip->valid = 0;
    }
  }
  releasesleep(&ip->lock);

  acquire(&icache.lock);
  ip->ref--;
  release(&icache.lock);
}

// Common idiom: unlock, then put.
void
iunlockput(struct inode *ip)
{
  iunlock(ip);
  iput(ip);
}

//PAGEBREAK!
// Inode content
//
// The content (data) associated with each inode is stored
// in blocks on the disk. The first NDIRECT block numbers
// are listed in ip->addrs[].  The next NINDIRECT blocks are
// listed in block ip->addrs[NDIRECT].

// Return the disk block address of the nth block in inode ip.
// If there is no such block, bmap allocates one.
//기존 인자에서 rw_flag 인자 추가, read할지 write할지 나타내는 인자.
static uint
bmap(struct inode *ip, uint bn, int rw_flag)
{
  uint addr, *a; //addr: 최종 반환될 디스트 물리 블록 주소, a: 블록 슬롯의 메모리 주소 포인터 변수
  struct buf *bp = 0; //간접 블록 버퍼 구조체 포인터 변수, 0이면 직접 블록
  ushort ref; //refcount를 저장해놓을 변수 선언

  //직접블록일때 a에 직접 블록 메모리 주소 할당.
  if(bn < NDIRECT){
    a = &ip->addrs[bn];
  }
  //간접블록일때
  else{
    bn -= NDIRECT; //간접 블록 내 인덱스 값 계산
    if(bn >= NINDIRECT)
      panic("bmap: out of range");

    uint indirect_addr; //간접 블록 주소 변수
    //간접 블록 주소가 0이면 새로 블록 할당
    if((indirect_addr = ip->addrs[NDIRECT]) == 0){
      indirect_addr = balloc(ip->dev);
      if(indirect_addr == 0) //실패
        return 0;
      ip->addrs[NDIRECT] = indirect_addr; //inode에 주소 기록
      iupdate(ip);
    }
    //간접블록 자체를 COW하는 로직, 공유되고 쓰기모드라면 수행
    else if(rw_flag == 1 && (ref = get_ref(indirect_addr)) > 1){
      uint new_indirect_addr; //새 간접 주소 변수
      struct buf *old_bp, *new_bp; //기존 블록 버퍼, 새 블록 버퍼 포인터 변수
    
      //새 간접 블록 할당
      if((new_indirect_addr = balloc(ip->dev)) == 0)
        return 0;
    
      //기존 간접 블록에서 새 간접 블록으로 멤버 복사
      old_bp = bread(ip->dev, indirect_addr);
      new_bp = bread(ip->dev, new_indirect_addr);
      memmove(new_bp->data, old_bp->data, BSIZE);
      log_write(new_bp);
      brelse(new_bp);
      brelse(old_bp);
      
      //inode가 새 간접 블록을 포인트
      ip->addrs[NDIRECT] = new_indirect_addr;
      iupdate(ip);
      
      //참조 카운트 감소, 새 간접 블록 주소로 설정
      bfree(ip->dev, indirect_addr);
      indirect_addr = new_indirect_addr;
    }
    //간접 블록을 읽어서 간접 블록 버퍼 내부 슬롯을 a가 가리킴
    bp = bread(ip->dev, indirect_addr);
    a = &((uint*)bp->data)[bn];
  }
  //a의 슬롯 주소 검사
  if((addr = *a) == 0){
    //블록 할당이 되어있지 않으면 새로 할당
    addr = balloc(ip->dev);
    //에러시 해제 후 0 리턴
    if(addr == 0){
      if(bp)
        brelse(bp);
      return 0;
    }
    *a = addr; //슬롯에 새 주소 기록
    if(bp)
      log_write(bp);
    else
      iupdate(ip);
  }
  else{
    //flag가 읽기거나 refcount가 1인, 즉 하나의 블록만 소유중인 경우 -> COW 하지 않는 경우
    if(rw_flag == 0 || (ref = get_ref(addr)) == 1){
      if(bp)
        brelse(bp);
      return addr;
    }
    //새 주소, 기존 블록, 새블록에 대한 변수들
    uint new_addr;
    struct buf *old_bp, *new_bp;
    
    //새 블록 할당 및 검사
    if((new_addr = balloc(ip->dev)) == 0){
      if(bp)
        brelse(bp);
      return 0;
    }
    
    //기존 블록 데이터를 새 블록에 복사
    old_bp = bread(ip->dev, addr);
    new_bp = bread(ip->dev, new_addr);
    memmove(new_bp->data, old_bp->data, BSIZE);
    log_write(new_bp); //수정되어 로그쓰기
    brelse(new_bp);
    brelse(old_bp);
  
    //간접블록 슬롯이 새블록을 포인터
    *a = new_addr;
    if(bp)
      log_write(bp);
    else
      iupdate(ip);
    
    bfree(ip->dev, addr); //기존 블록 refcount 1 감소
    addr = new_addr; //새 주소 반환
  }
  if(bp)
    brelse(bp);
  return addr;
}

// Truncate inode (discard contents).
// Only called when the inode has no links
// to it (no directory entries referring to it)
// and has no in-memory reference to it (is
// not an open file or current directory).
static void
itrunc(struct inode *ip)
{
  int i, j;
  struct buf *bp;
  uint *a;

  for(i = 0; i < NDIRECT; i++){
    if(ip->addrs[i]){
      bfree(ip->dev, ip->addrs[i]);
      ip->addrs[i] = 0;
    }
  }

  if(ip->addrs[NDIRECT]){
    bp = bread(ip->dev, ip->addrs[NDIRECT]);
    a = (uint*)bp->data;
    for(j = 0; j < NINDIRECT; j++){
      if(a[j])
        bfree(ip->dev, a[j]);
    }
    brelse(bp);
    bfree(ip->dev, ip->addrs[NDIRECT]);
    ip->addrs[NDIRECT] = 0;
  }

  ip->size = 0;
  iupdate(ip);
}

// Copy stat information from inode.
// Caller must hold ip->lock.
void
stati(struct inode *ip, struct stat *st)
{
  st->dev = ip->dev;
  st->ino = ip->inum;
  st->type = ip->type;
  st->nlink = ip->nlink;
  st->size = ip->size;
}

//PAGEBREAK!
// Read data from inode.
// Caller must hold ip->lock.
int
readi(struct inode *ip, char *dst, uint off, uint n)
{
  uint tot, m;
  struct buf *bp;

  if(ip->type == T_DEV){
    if(ip->major < 0 || ip->major >= NDEV || !devsw[ip->major].read)
      return -1;
    return devsw[ip->major].read(ip, dst, n);
  }

  if(off > ip->size || off + n < off)
    return -1;
  if(off + n > ip->size)
    n = ip->size - off;

  for(tot=0; tot<n; tot+=m, off+=m, dst+=m){
    bp = bread(ip->dev, bmap(ip, off/BSIZE, 0)); // bmap에 0 (읽기) 플래그 인자 추가
    m = min(n - tot, BSIZE - off%BSIZE);
    memmove(dst, bp->data + off%BSIZE, m);
    brelse(bp);
  }
  return n;
}

// PAGEBREAK!
// Write data to inode.
// Caller must hold ip->lock.
int
writei(struct inode *ip, char *src, uint off, uint n)
{
  uint tot, m;
  struct buf *bp;

  if(ip->type == T_DEV){
    if(ip->major < 0 || ip->major >= NDEV || !devsw[ip->major].write)
      return -1;
    return devsw[ip->major].write(ip, src, n);
  }

  if(off > ip->size || off + n < off)
    return -1;
  if(off + n > MAXFILE*BSIZE)
    return -1;

  for(tot=0; tot<n; tot+=m, off+=m, src+=m){
    bp = bread(ip->dev, bmap(ip, off/BSIZE, 1)); //bmap에 1(쓰기) 플래그 인자 추가
    m = min(n - tot, BSIZE - off%BSIZE);
    memmove(bp->data + off%BSIZE, src, m);
    log_write(bp);
    brelse(bp);
  }

  if(n > 0 && off > ip->size){
    ip->size = off;
    iupdate(ip);
  }
 return n; 
}

//PAGEBREAK!
// Directories

int
namecmp(const char *s, const char *t)
{
  return strncmp(s, t, DIRSIZ);
}

// Look for a directory entry in a directory.
// If found, set *poff to byte offset of entry.
struct inode*
dirlookup(struct inode *dp, char *name, uint *poff)
{
  uint off, inum;
  struct dirent de;

  if(dp->type != T_DIR)
    panic("dirlookup not DIR");

  for(off = 0; off < dp->size; off += sizeof(de)){
    if(readi(dp, (char*)&de, off, sizeof(de)) != sizeof(de))
      panic("dirlookup read");
    if(de.inum == 0)
      continue;
    if(namecmp(name, de.name) == 0){
      // entry matches path element
      if(poff)
        *poff = off;
      inum = de.inum;
      return iget(dp->dev, inum);
    }
  }

  return 0;
}

// Write a new directory entry (name, inum) into the directory dp.
int
dirlink(struct inode *dp, char *name, uint inum)
{
  int off;
  struct dirent de;
  struct inode *ip;

  // Check that name is not present.
  if((ip = dirlookup(dp, name, 0)) != 0){
    iput(ip);
    return -1;
  }

  // Look for an empty dirent.
  for(off = 0; off < dp->size; off += sizeof(de)){
    if(readi(dp, (char*)&de, off, sizeof(de)) != sizeof(de))
      panic("dirlink read");
    if(de.inum == 0)
      break;
  }

  strncpy(de.name, name, DIRSIZ);
  de.inum = inum;
  if(writei(dp, (char*)&de, off, sizeof(de)) != sizeof(de))
    panic("dirlink");

  return 0;
}

//PAGEBREAK!
// Paths

// Copy the next path element from path into name.
// Return a pointer to the element following the copied one.
// The returned path has no leading slashes,
// so the caller can check *path=='\0' to see if the name is the last one.
// If no name to remove, return 0.
//
// Examples:
//   skipelem("a/bb/c", name) = "bb/c", setting name = "a"
//   skipelem("///a//bb", name) = "bb", setting name = "a"
//   skipelem("a", name) = "", setting name = "a"
//   skipelem("", name) = skipelem("////", name) = 0
//
static char*
skipelem(char *path, char *name)
{
  char *s;
  int len;

  while(*path == '/')
    path++;
  if(*path == 0)
    return 0;
  s = path;
  while(*path != '/' && *path != 0)
    path++;
  len = path - s;
  if(len >= DIRSIZ)
    memmove(name, s, DIRSIZ);
  else {
    memmove(name, s, len);
    name[len] = 0;
  }
  while(*path == '/')
    path++;
  return path;
}

// Look up and return the inode for a path name.
// If parent != 0, return the inode for the parent and copy the final
// path element into name, which must have room for DIRSIZ bytes.
// Must be called inside a transaction since it calls iput().
static struct inode*
namex(char *path, int nameiparent, char *name)
{
  struct inode *ip, *next;

  if(*path == '/')
    ip = iget(ROOTDEV, ROOTINO);
  else
    ip = idup(myproc()->cwd);

  while((path = skipelem(path, name)) != 0){
    ilock(ip);
    if(ip->type != T_DIR){
      iunlockput(ip);
      return 0;
    }
    if(nameiparent && *path == '\0'){
      // Stop one level early.
      iunlock(ip);
      return ip;
    }
    if((next = dirlookup(ip, name, 0)) == 0){
      iunlockput(ip);
      return 0;
    }
    iunlockput(ip);
    ip = next;
  }
  if(nameiparent){
    iput(ip);
    return 0;
  }
  return ip;
}

struct inode*
namei(char *path)
{
  char name[DIRSIZ];
  return namex(path, 0, name);
}

struct inode*
nameiparent(char *path, char *name)
{
  return namex(path, 1, name);
}

//정수형 n을 문자열로 변환하여 s에 저장하는 함수
static void
itoa(int n, char *s)
{
  char buf[16]; //숫자 뒤집어서 임시로 저장할 버퍼 변수
  int i = 0, j = 0;
  
  //0이면 0
  if(n == 0){
    s[0] = '0';
    s[1] = '\0';
    return;
  }
  
  //숫자를 뒤집어서 버퍼에 저장
  while(n > 0){
    buf[i++] = (n % 10) + '0';
    n /= 10;
  }
  
  //1 자리수 0 패딩 처리
  if(i == 1)
    s[j++] = '0';

  //다시 뒤집으면서 원래 순서로 저장
  while(i > 0){
    s[j++] = buf[--i];
  }
  s[j] = '\0';
}

//블록 refcount를 1 증가시키는 함수
static void
inc_ref(uint bno)
{
  ushort ref = get_ref(bno);
  set_ref(bno, ref + 1);
}

//디렉토리를 재귀적으로 복사하는 함수
static void
copy_recursive(struct inode *src_dp, struct inode *dst_dp)
{
  struct dirent de; //디렉토리 엔트리 구조체 변수
  struct inode *src_ip, *dst_ip; //inode 포인터 구조체 변수
  
  //src_dp 디렉토리를 순회
  for(uint off=0;off<src_dp->size;off+=sizeof(de)){
    if(readi(src_dp, (char*)&de, off, sizeof(de)) != sizeof(de))
      panic("copy_recursive: readi failed");
    if(de.inum == 0)
      continue;
    
    //'.'이거나 '..'이면 넘기기
    if(namecmp(de.name, ".") == 0 || namecmp(de.name, "..") == 0)
      continue;
    
    //src의 inode를 가져옴
    src_ip = iget(src_dp->dev, de.inum);
    ilock(src_ip);
    
    //snapshot 디렉토리라면 넘기기
    if(src_dp->inum == ROOTINO && namecmp(de.name, "snapshot") == 0){
      iunlockput(src_ip);
      continue;
    }
    
    //T_DEV 파일 넘기기
    if(src_ip->type == T_DEV){
      iunlockput(src_ip);
      continue;
    }
    
    //dst의 inode를 새로 할당
    dst_ip = ialloc(dst_dp->dev, src_ip->type);
    if(dst_ip == 0)
      panic("copy_recursive: dst ialloc failed");
    
    ilock(dst_ip);

    //src 멤버 복사
    dst_ip->type = src_ip->type;
    dst_ip->major = src_ip->major;
    dst_ip->minor = src_ip->minor;
    dst_ip->nlink = 1;
    
    //디렉토리에 대한 처리
    if(dst_ip->type == T_DIR){
      dst_ip->size = 0;
      
      //빈 디렉토리에 . 과 .. 생성
      if(dirlink(dst_ip, ".", dst_ip->inum) < 0 || dirlink(dst_ip, "..", dst_dp->inum) < 0)
        panic("copy_recursive: create dots failed");
    }
    else{
      //데이터 블록 포인터 복사
      dst_ip->size = src_ip->size;
      memmove(dst_ip->addrs, src_ip->addrs, sizeof(src_ip->addrs));

    //블록 순회하며 refcount값 1씩 증가시키기
      for(int i=0;i<NDIRECT;i++){
        if(dst_ip->addrs[i] != 0)
          inc_ref(dst_ip->addrs[i]);
      }

      //간접 블록 처리
      if(dst_ip->addrs[NDIRECT] != 0){
        inc_ref(dst_ip->addrs[NDIRECT]); //간접블록 refcount 1 증가
        struct buf *bp = bread(src_ip->dev, dst_ip->addrs[NDIRECT]); //디스크 블록을 가져와서 버퍼에 저장
        uint *a = (uint*)bp->data; //블록 데이터를 번호 목록으로 가져와서 저장
        //블록 번호 목록을 스캔하며 refcount 1증가
        for(int j=0;j<NINDIRECT;j++){
          if(a[j] != 0)
            inc_ref(a[j]);
        }
        brelse(bp);
      }
    }
    iupdate(dst_ip); //새 inode 디스크 업데이트
    
    //새 inode를 dst 디렉토리에 연결
    if(dirlink(dst_dp, de.name, dst_ip->inum) < 0)
      panic("copy_recursive: dirlink failed");

    //복사한 항목이 디렉토리면 재귀 복사 호출
    if(dst_ip->type == T_DIR){
      copy_recursive(src_ip, dst_ip);
    }
    
    //inode 정리
    iunlockput(src_ip);
    iunlockput(dst_ip);
  }
}

//스냅샷을 생성하고 성공시 ID를, 실패시 -1을 리턴하는 함수
int
snapshot_create(void)
{
  int snap_id = -1; //기본 값 -1인 id 값
  char snap_name[DIRSIZ]; //스냅샷 ID를 파일이름으로 사용하는 문자열 버퍼
  struct inode *snapdir_ip, *new_snap_root_ip, *root_ip; //스냅샷 dir inode, 새로 생성될 스냅샷 dir inode, 현재 파일 루트 dir inode
  
  //경로명으로 inode 포인터 찾기
  if((snapdir_ip = namei("/snapshot")) == 0){
    cprintf("snapshot_create: /snapshot is not found\n");
    return -1;
  }
  ilock(snapdir_ip); //inode 락

  //1부터 최대 snapshot id 만큼 순회하여 사용가능한 ID를 찾기
  for(int id=1;id <= MAXSNAPS;id++){
    itoa(id, snap_name);
    if(dirlookup(snapdir_ip, snap_name, 0) == 0){
      snap_id = id;
      break;
    }
  }

  //id가 여전히 디폴트 값일때 처리
  if(snap_id == -1){
    cprintf("snapshot_create: no available snapshot ID (max: %d)\n", MAXSNAPS);
    iunlockput(snapdir_ip);
    return -1;
  }

  begin_op(); //트랜젝션 시작
  
  //디스크에서 새로운 inode 할당
  if((new_snap_root_ip = ialloc(snapdir_ip->dev, T_DIR)) == 0){
    cprintf("snapshot_create: ialloc failed\n");
    iunlockput(snapdir_ip);
    end_op();
    return -1;
  }

  ilock(new_snap_root_ip); //새 스냅샷 inode 락
  
  //nlink 1로 설정후 디스크 반영
  new_snap_root_ip->nlink = 1;
  iupdate(new_snap_root_ip);

  //'.'이거나 '..'을 찾기
  if(dirlink(new_snap_root_ip, ".", new_snap_root_ip->inum) < 0 ||
     dirlink(new_snap_root_ip, "..", snapdir_ip->inum) < 0) {
    cprintf("snapshot_create: failed to link . or ..\n");
    new_snap_root_ip->nlink = 0;
    iupdate(new_snap_root_ip);
    iunlockput(new_snap_root_ip);
    iunlockput(snapdir_ip);
    end_op();
    return -1;
  }
  
  //찾아 놓은 ID 문자열을 이름으로 하여 새로 할당한 스냅샷에 inode 연결
  if(dirlink(snapdir_ip, snap_name, new_snap_root_ip->inum) < 0) {
    cprintf("snapshot_create: failed to link new dir into /snapshot\n");
    new_snap_root_ip->nlink = 0;
    iupdate(new_snap_root_ip);
    iunlockput(new_snap_root_ip);
    iunlockput(snapdir_ip);
    end_op();
    return -1;
  }

  iunlockput(snapdir_ip); //스냅샷 락 해제, 참조 카운트 감소

  //루트 디렉토리 inode를 찾아서 root_ip에 저장
  if((root_ip = namei("/")) == 0) {
     cprintf("snapshot_create: root / not found\n");
     iunlockput(new_snap_root_ip);
     iput(snapdir_ip);
     end_op();
     return -1;
  }
  ilock(root_ip); //root inode 락

  copy_recursive(root_ip, new_snap_root_ip); //재귀적 복사를 새로운 스냅샷에서 루트로 시행
  
  //락 정리
  iunlockput(root_ip);
  iunlockput(new_snap_root_ip);

  end_op(); //트랜젝션 종료

  return snap_id; //ID 반환
}

//특정 이름 항목을 제외한 디렉토리 내용을 재귀적으로 제거하는 함수
static void
remove_recursive_except(struct inode *dp, const char *except_name)
{
  struct dirent de; //디렉토리 엔트리 임시 변수
  struct inode *ip; //inode 구조체 포인터 변수
  
  //offset 변수를 통해 디렉토리 파일을 순회
  for(uint off=0;off<dp->size;off+=sizeof(de)){
    //dp inode에서 de 변수로 데이터 읽어오기
    if(readi(dp, (char*)&de, off, sizeof(de)) != sizeof(de))
      panic("remove_recursive_except: readi");
    if(de.inum == 0) //빈항목
      continue;
    
    //현재, 상위 디렉토리 건너뛰기
    if(namecmp(de.name, ".") == 0 || namecmp(de.name, "..") == 0)
      continue;
    
    //예외 이름 항목 제외하기
    if(except_name && namecmp(de.name, except_name) == 0)
      continue;
    
    //inode 포인터 가져오기, inode 락
    ip = iget(dp->dev, de.inum);
    ilock(ip);

    //디렉토리라면 내부 먼저 제거
    if(ip->type == T_DIR)
      remove_recursive_except(ip, 0);
    
    //부모 디렉토리에서 항목 제거
    struct dirent empty_de;
    memset(&empty_de, 0, sizeof(empty_de));
    if(writei(dp, (char*)&empty_de, off, sizeof(de)) != sizeof(de))
      panic("remove_recursive_except: writei");
    
    //링크 카운트 초기화
    ip->nlink = 0;
    iupdate(ip);

    iunlockput(ip);
  }
}

//스냅샷 복구하는 커널 함수 성공시 0, 실패시 -1 리턴
int
snapshot_rollback(int snap_id)
{
  char snap_name[DIRSIZ]; //snap_id를 문자열로 바꿔 저장할 배열
  struct inode *snapdir_ip, *snap_root_ip, *current_root_ip; //부모 디렉토리 ip, 원본 디렉토리 ip, 롤백할 디렉토리 ip
  
  // /snapshot 디렉토리 찾기
  if((snapdir_ip = namei("/snapshot")) == 0){
    cprintf("snapshot_rollback: /snapshot is not found\n");
    return -1;
  }
  
  //문자열 변환
  itoa(snap_id, snap_name);
  
  // /snapshot에서 id 항목 찾기
  ilock(snapdir_ip);
  if((snap_root_ip = dirlookup(snapdir_ip, snap_name, 0)) == 0){
    iunlockput(snapdir_ip);
    cprintf("snapshot_rollback: invalid snap_id %d\n", snap_id);
    return -1;
  }
  iunlock(snapdir_ip);
  
  //현재 루트 inode 찾기
  if((current_root_ip = namei("/")) == 0){
    cprintf("snapshot_rollback: root / not found\n");
    iput(snapdir_ip);
    iput(snap_root_ip);
    return -1;
  }
  
  begin_op(); //트랜젝션 시작
  ilock(current_root_ip);
  remove_recursive_except(current_root_ip, "snapshot"); //디렉토리 내부 삭제

  ilock(snap_root_ip);
  copy_recursive(snap_root_ip, current_root_ip); //현 디렉토리에 루트 디렉토리를 복사
  iunlock(snap_root_ip);

  iunlock(current_root_ip);

  end_op(); //트랜젝션 종료
  
  //inode 해제
  iput(snapdir_ip);
  iput(snap_root_ip);
  iput(current_root_ip);

  return 0;
}

//인자로 받은 ID의 스냅샷을 삭제, 성공시 0, 실패시 -1을 리턴
int
snapshot_delete(int snap_id)
{
  char snap_name[DIRSIZ]; //snap_id를 문자열로 바꿔 저장할 배열
  uint off; //스냅샷의 offset 변수
  struct inode *snapdir_ip, *snap_root_ip; //부모 디렉토리 ip, 삭제할 디렉토리 ip
  
  // /snapshot를 가져오기
  if((snapdir_ip = namei("/snapshot")) == 0){
    cprintf("snapshot_delete: /snapshot not found\n");
    return -1;
  }

  itoa(snap_id, snap_name); //문자열 변환
  
  // 스냅샷 이름을 찾아서 offset을 받아오기
  ilock(snapdir_ip);
  if((snap_root_ip = dirlookup(snapdir_ip, snap_name, &off)) == 0){
    iunlockput(snapdir_ip);
    cprintf("snapshot_delete: invalid snap_id %d\n", snap_id);
    return -1;
  }

  begin_op(); //트랜젝션 시작
  ilock(snap_root_ip);
  remove_recursive_except(snap_root_ip, 0); //대상 디렉토리 내부 제거
  iunlock(snap_root_ip);
  
  //부모 디렉토리의 링크 삭제
  struct dirent empty_de;
  memset(&empty_de, 0, sizeof(empty_de));
  
  if(writei(snapdir_ip, (char*)&empty_de, off, sizeof(empty_de)) != sizeof(empty_de))
    panic("snapshot_delete: writei");

  iunlockput(snapdir_ip);
  
  //루트 스냅샷 inode 삭제
  ilock(snap_root_ip);
  snap_root_ip->nlink = 0;
  iupdate(snap_root_ip);
  iunlockput(snap_root_ip);

  end_op(); //트랜젝션 종료

  return 0;
}

//파일 이름을 받아 해당 inode 블록 주소 정보를 유저공간으로 복사하는 커널 함수, 성공시 0, 실패시 -1 리턴
int
get_file_addrs(char *filename, uint *user_direct_addrs, uint *user_indirect_addrs)
{
  struct inode *ip; //inode 포인터 구조체 변수
  struct buf *bp = 0; //블록 버퍼 구조체 포인터 변수
  int ret = 0; //리턴값 변수

  begin_op(); //트랜젝션 시작
  
  //파일이름으로 inode 찾기
  if((ip = namei(filename)) == 0){
    end_op();
    return -1;
  }
  ilock(ip);
  
  //직접, 간접 포인터 배열을 복사
  if(copyout(myproc()->pgdir, (uint)user_direct_addrs, (char*)ip->addrs, sizeof(ip->addrs)) < 0)
    ret = -1;

  //ret가 0일때 indirect 블록 처리
  if(ret == 0 && ip->addrs[NDIRECT]){
    bp = bread(ip->dev, ip->addrs[NDIRECT]); //간접 블록 읽기
    if(bp == 0){
      ret = -1;
    }
    else{ //간접 블록 데이터 복사
      if(copyout(myproc()->pgdir, (uint)user_indirect_addrs, bp->data, BSIZE) < 0){
        ret = -1;
      }
      brelse(bp);
    }
  }
  iunlockput(ip);
  end_op(); //트랜젝션 종료

  return ret;
}
