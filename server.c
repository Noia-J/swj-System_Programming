/* server.c */
#include "common.h"

#define MAX_CLNT 2

int clnt_socks[MAX_CLNT];
int clnt_scores[MAX_CLNT] = {0, };
int clnt_dead[MAX_CLNT] = {0, };
int clnt_restart[MAX_CLNT] = {0, };
int clnt_cnt = 0;
pthread_mutex_t mutx;

void *handle_clnt(void *arg);
void send_msg_to_peer(Packet *p, int sender_idx);
void broadcast(Packet *p);
void check_game_over();
void reset_game_state();
void error_handling(char *msg);

int main(int argc, char *argv[]) {
    int serv_sock, clnt_sock;
    struct sockaddr_in serv_adr, clnt_adr;
    socklen_t clnt_adr_sz;
    pthread_t t_id;

    if (argc != 2) {
        printf("Usage : %s <port>\n", argv[0]);
        exit(1);
    }

    pthread_mutex_init(&mutx, NULL);
    serv_sock = socket(PF_INET, SOCK_STREAM, 0);
    
    int opt = 1;
    setsockopt(serv_sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    memset(&serv_adr, 0, sizeof(serv_adr));
    serv_adr.sin_family = AF_INET;
    serv_adr.sin_addr.s_addr = htonl(INADDR_ANY);
    serv_adr.sin_port = htons(atoi(argv[1]));

    if (bind(serv_sock, (struct sockaddr*)&serv_adr, sizeof(serv_adr)) == -1)
        error_handling("bind() error");
    if (listen(serv_sock, 5) == -1)
        error_handling("listen() error");

    printf(">>> Game Server Started. Waiting for players...\n");

    while (1) {
        clnt_adr_sz = sizeof(clnt_adr);
        clnt_sock = accept(serv_sock, (struct sockaddr*)&clnt_adr, &clnt_adr_sz);

        pthread_mutex_lock(&mutx);
        if (clnt_cnt >= MAX_CLNT) {
            close(clnt_sock);
            pthread_mutex_unlock(&mutx);
            continue;
        }

        int id = clnt_cnt;
        clnt_socks[id] = clnt_sock;
        clnt_cnt++;
        printf("[Info] Player %d Connected.\n", id + 1);

        int *arg = malloc(sizeof(int));
        *arg = id;
        pthread_create(&t_id, NULL, handle_clnt, (void*)arg);
        pthread_detach(t_id);

        // 2명 접속 시 게임 시작 (카운트다운)
        if (clnt_cnt == 2) {
            printf("[Info] All players ready. Starting game in 3 seconds...\n");
            sleep(1);
            Packet start_pkt = {MSG_START, 0, 0};
            broadcast(&start_pkt);
            reset_game_state();
        }
        pthread_mutex_unlock(&mutx);
    }
    close(serv_sock);
    return 0;
}

void *handle_clnt(void *arg) {
    int id = *((int*)arg);
    free(arg);
    int sock = clnt_socks[id];
    Packet pkt;

    while (read(sock, &pkt, sizeof(Packet)) > 0) {
        if (pkt.type == MSG_SCORE || pkt.type == MSG_ATTACK_SPD) {
            if (pkt.type == MSG_SCORE) {
                pthread_mutex_lock(&mutx);
                clnt_scores[id] = pkt.score;
                pthread_mutex_unlock(&mutx);
            }
            // 점수나 공격은 상대에게 즉시 전달
            send_msg_to_peer(&pkt, id);
        }
        else if (pkt.type == MSG_DEAD) {
            pthread_mutex_lock(&mutx);
            clnt_dead[id] = 1;
            clnt_scores[id] = pkt.score;
            printf("[Info] Player %d died. Score: %d\n", id+1, pkt.score);
            pthread_mutex_unlock(&mutx);
            
            // 상대에게 사망 사실 알림 (관전 UI용)
            send_msg_to_peer(&pkt, id);
            
            // 둘 다 죽었는지 확인
            check_game_over();
        }
        else if (pkt.type == MSG_RESTART) {
            pthread_mutex_lock(&mutx);
            clnt_restart[id] = 1;
            // 둘 다 재시작 요청 시
            if (clnt_restart[0] && clnt_restart[1]) {
                printf("[Info] Restarting game...\n");
                reset_game_state();
                Packet start = {MSG_START, 0, 0};
                broadcast(&start);
            }
            pthread_mutex_unlock(&mutx);
        }
    }

    pthread_mutex_lock(&mutx);
    clnt_cnt--;
    close(sock);
    pthread_mutex_unlock(&mutx);
    return NULL;
}

void check_game_over() {
    pthread_mutex_lock(&mutx);
    if (clnt_dead[0] && clnt_dead[1]) {
        printf("[Info] All players finished. Sending results.\n");
        // Player 0에게 전송
        Packet p0 = {MSG_RESULT, clnt_scores[0], clnt_scores[1]};
        write(clnt_socks[0], &p0, sizeof(Packet));
        
        // Player 1에게 전송
        Packet p1 = {MSG_RESULT, clnt_scores[1], clnt_scores[0]};
        write(clnt_socks[1], &p1, sizeof(Packet));
    }
    pthread_mutex_unlock(&mutx);
}

void reset_game_state() {
    clnt_scores[0] = 0; clnt_scores[1] = 0;
    clnt_dead[0] = 0; clnt_dead[1] = 0;
    clnt_restart[0] = 0; clnt_restart[1] = 0;
}

void send_msg_to_peer(Packet *p, int sender_idx) {
    pthread_mutex_lock(&mutx);
    int peer_idx = (sender_idx == 0) ? 1 : 0;
    if (clnt_cnt > peer_idx) write(clnt_socks[peer_idx], p, sizeof(Packet));
    pthread_mutex_unlock(&mutx);
}

void broadcast(Packet *p) {
    for(int i=0; i<clnt_cnt; i++) write(clnt_socks[i], p, sizeof(Packet));
}

void error_handling(char *msg) {
    perror(msg); exit(1);
}
