# 🚀 xv6 커널 분석 및 구현 프로젝트

숭실대학교 컴퓨터학부 운영체제 실습 과정을 통해 교육용 운영체제인 **xv6**의 커널 소스코드를 직접 수정하고, 시스템 콜, 스케줄러, 메모리 관리, 파일 시스템의 핵심 기능을 설계 및 구현한 프로젝트입니다.

---

## 📝 Project Overview
본 프로젝트는 시스템의 Low-level부터 이해하기 위해 xv6 커널을 분석하고, 현대 운영체제의 핵심 메커니즘을 직접 이식하며 문제 해결 능력을 기르는 데 초점을 맞추었습니다.

- **Date:** 2025.09.01 ~ 2025.11.26
- **Environment:** C, xv6, Linux, QEMU Emulator
- **Report:** [🔗 Notion 상세 보고서 바로가기](https://www.notion.so/xv6-1f5a37f5177d83219e0101f03eda4afc?source=copy_link)

---

## 🛠️ Key Implementations

### [Lab 1] System Call & User Application
커널 레벨의 기능을 확장하고 사용자 응용 프로그램으로의 데이터 복사 메커니즘을 이해하고 해당 기능의 시스템콜을 구현했습니다.
- **주요 기능:** `hello_number`, `get_procinfo` 시스템 콜 구현
- **핵심 기술:** 커널 인자 획득(`argint`), 프로세스 테이블(`ptable`) 접근 및 사용자 공간 데이터 복사(`copyout`)

### [Lab 2] Stride Scheduler
기존 라운드 로빈(RR) 방식을 대체하여 프로세스별 티켓 수에 비례해 CPU를 할당하는 결정론적 비례 배분 방식의 stride 스케줄러를 구현했습니다.
- **주요 기능:** `settickets` 시스템 콜, Pass/Stride 기반 스케줄링 알고리즘
- **핵심 기술:** 누적 Pass 값의 오버플로우 방지(Rebase) 로직, 거리 최대값(Distance Max) 관리 및 Preemption 처리

### [Lab 3] Memory Management & Inverted Page Table (IPT)
물리 메모리 프레임을 전역적으로 추적하고, 메모리 효율을 극대화하는 역페이지 테이블 구조를 설계했습니다.
- **주요 기능:** `dump_physmem_info`, `vtop`, `phys2virt` 시스템 콜
- **핵심 기술:** 해시 테이블 기반 **Inverted Page Table(IPT)**, 소프트웨어 TLB 캐시 매핑, kalloc/kfree 훅(Hook)을 통한 프레임 상태 추적

### [Lab 4] File System Snapshot with COW (Copy-On-Write)
파일 시스템의 상태를 보존하고 복구할 수 있는 효율적인 스냅샷 기능을 COW 기법으로 구현했습니다.
- **주요 기능:** `snapshot_create`, `snapshot_rollback`, `snapshot_delete`
- **핵심 기술:** 디스크 블록 참조 횟수(Reference Count) 관리, 간접 블록(Indirect Block)을 포함한 Multi-level COW 로직, 재귀적 디렉토리 캡처 및 복구 알고리즘

---

## 📂 Repository Structure
```bash
.
├── lab1/           # System Call & User Application
├── lab2/           # Stride Scheduler
├── lab3/           # Memory Management & IPT
└── lab4/           # File System Snapshot with COW