#ifndef COMMON_H
#define COMMON_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <pthread.h>
#include <time.h>
#include <ncurses.h>

#define PORT 9000
#define BUF_SIZE 1024

// 게임 설정
#define INIT_WIDTH 40
#define INIT_HEIGHT 20
#define GAME_LIMIT 180      // 3분
#define BASE_DELAY 100000   // 0.1초

// 패킷 타입
enum {
    MSG_START = 1,      // 게임 시작 (카운트다운)
    MSG_SCORE,          // 점수 갱신 (맵 축소 트리거)
    MSG_ATTACK_SPD,     // 속도 공격
    MSG_DEAD,           // 플레이어 사망 (관전 진입)
    MSG_RESULT,         // 최종 결과 전송
    MSG_RESTART         // 재시작 요청
};

typedef struct {
    int type;
    int score;          // 내 점수
    int opp_score;      // 상대 점수 (결과 전송용)
} Packet;

#endif
