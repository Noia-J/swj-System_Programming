/* client.c - 최종 완성본 */
#include "common.h"

// 게임 상태
enum State { WAIT_OPP, COUNTDOWN, PLAYING, SPECTATING, RESULT };

// 전역 변수 (스레드 공유)
int sock;
int my_score = 0, opp_score = 0;
int final_my = 0, final_opp = 0;
int map_w = INIT_WIDTH, map_h = INIT_HEIGHT;
int cur_delay = BASE_DELAY;
enum State game_state = WAIT_OPP;
pthread_mutex_t mutx;

// 뱀 & 먹이
typedef struct { int x, y; } Point;
Point snake[200];
int snake_len = 3;
Point food;

// 로직 변수
time_t eat_times[5] = {0};
int eat_idx = 0;
int shrink_flags[3] = {0, 0, 0}; // 100, 200, 300점 트리거

// 함수 선언
void *recv_thread(void *arg);
void send_packet(int type, int val);
void init_ui();
void init_game_data();
void draw_ui(int time_left);
void draw_countdown();
void draw_result();
void game_loop();

int main(int argc, char *argv[]) {
    struct sockaddr_in serv_addr;
    pthread_t t_id;

    if (argc != 3) {
        printf("Usage : %s <IP> <port>\n", argv[0]);
        exit(1);
    }

    sock = socket(PF_INET, SOCK_STREAM, 0);
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_addr.s_addr = inet_addr(argv[1]);
    serv_addr.sin_port = htons(atoi(argv[2]));

    if (connect(sock, (struct sockaddr*)&serv_addr, sizeof(serv_addr)) == -1) {
        perror("Connect failed"); exit(1);
    }

    // [수정됨] 초기화 함수 호출 (내부에 nodelay 설정 추가됨)
    init_ui();
    
    pthread_mutex_init(&mutx, NULL);
    pthread_create(&t_id, NULL, recv_thread, (void*)&sock);

    while (1) {
        // 1. 대기 화면
        while (game_state == WAIT_OPP) {
            clear();
            attron(A_BOLD);
            mvprintw(LINES/2, COLS/2 - 15, "Waiting for opponent...");
            attroff(A_BOLD);
            refresh();
            usleep(100000);
        }

        // 2. 카운트다운
        if (game_state == COUNTDOWN) {
            draw_countdown();
            pthread_mutex_lock(&mutx);
            game_state = PLAYING;
            pthread_mutex_unlock(&mutx);
        }

        // 3. 게임 시작
        init_game_data();
        
        // [안전장치] 게임 루프 시작 전 Non-blocking 모드 확실하게 설정
        nodelay(stdscr, TRUE); 
        game_loop(); 

        // 4. 결과창 (둘 다 죽은 후)
        if (game_state == RESULT) {
            draw_result();
            // 결과창에서는 입력을 기다려야 하므로 Blocking 모드로 전환
            nodelay(stdscr, FALSE); 
            
            int ch;
            while((ch = getch())) {
                if (ch == 'y' || ch == 'Y') {
                    send_packet(MSG_RESTART, 0);
                    game_state = WAIT_OPP;
                    // 재시작 시 다시 Non-blocking 설정 (원래 있던 코드)
                    nodelay(stdscr, TRUE); 
                    break;
                } else if (ch == 'q' || ch == 'Q') {
                    endwin(); close(sock); exit(0);
                }
            }
        }
    }
    return 0;
}

// 게임 및 관전 루프
void game_loop() {
    int dir_x = 1, dir_y = 0;
    time_t start_time = time(NULL);
    int ch;

    while (game_state == PLAYING || game_state == SPECTATING) {
        // === [관전 모드] ===
        if (game_state == SPECTATING) {
            draw_ui(0); // UI 갱신 (상대 점수 확인용)
            attron(COLOR_PAIR(5) | A_BOLD | A_BLINK);
            mvprintw(LINES/2, COLS/2 - 12, " YOU DIED! Spectating... ");
            attroff(COLOR_PAIR(5) | A_BOLD | A_BLINK);
            refresh();
            usleep(100000);
            continue;
        }

        // === [플레이 모드] ===
        // 시간 제한 확인
        int elapsed = (int)(time(NULL) - start_time);
        int time_left = GAME_LIMIT - elapsed;
        if (time_left <= 0) {
            game_state = SPECTATING;
            send_packet(MSG_DEAD, my_score);
            continue;
        }

        // 키 입력 (Non-blocking이므로 입력 없으면 바로 ERR 반환하고 넘어감)
        ch = getch();
        if (ch != ERR) {
            switch(ch) {
                case KEY_UP:    if(dir_y==0) {dir_x=0; dir_y=-1;} break;
                case KEY_DOWN:  if(dir_y==0) {dir_x=0; dir_y=1;} break;
                case KEY_LEFT:  if(dir_x==0) {dir_x=-1; dir_y=0;} break;
                case KEY_RIGHT: if(dir_x==0) {dir_x=1; dir_y=0;} break;
                case 'q':       
                    game_state = SPECTATING;
                    send_packet(MSG_DEAD, my_score);
                    continue;
            }
        }

        // 이동 및 충돌 체크
        pthread_mutex_lock(&mutx);
        
        // 꼬리 이동
        for(int i=snake_len-1; i>0; i--) snake[i] = snake[i-1];
        snake[0].x += dir_x;
        snake[0].y += dir_y;

        // 벽 충돌 (맵 축소 반영) - 벽은 여전히 충돌 시 사망
        if (snake[0].x <= 0 || snake[0].x >= map_w-1 || 
            snake[0].y <= 0 || snake[0].y >= map_h-1) {
            game_state = SPECTATING;
            send_packet(MSG_DEAD, my_score);
            pthread_mutex_unlock(&mutx);
            continue;
        }
        
        // ** 자기 몸 충돌 체크 로직 삭제됨 (Overlap 허용) **

        if (game_state == SPECTATING) {
             pthread_mutex_unlock(&mutx);
             continue; 
        }

        // 먹이 섭취
        if (snake[0].x == food.x && snake[0].y == food.y) {
            snake_len++;
            my_score += 10;
            send_packet(MSG_SCORE, my_score);

            // [속도 공격] 1분 내 5개
            time_t now = time(NULL);
            eat_times[eat_idx] = now;
            int old = (eat_idx + 1) % 5;
            if (eat_times[old] != 0 && (now - eat_times[old] <= 60)) {
                send_packet(MSG_ATTACK_SPD, 0);
                memset(eat_times, 0, sizeof(eat_times));
            }
            eat_idx = (eat_idx + 1) % 5;

            // 새 먹이
            food.x = (rand() % (map_w - 2)) + 1;
            food.y = (rand() % (map_h - 2)) + 1;
        }
        pthread_mutex_unlock(&mutx);

        draw_ui(time_left);
        usleep(cur_delay);
    }
}

// GUI 그리기
void draw_ui(int time_left) {
    erase();
    int cy = (LINES - map_h) / 2;
    int cx = (COLS - map_w) / 2;

    // 1. 정보창 (내 점수 아래 상대 점수)
    attron(COLOR_PAIR(4) | A_BOLD);
    mvprintw(cy - 3, cx, "TIME: %02d:%02d", time_left/60, time_left%60);
    mvprintw(cy - 2, cx + map_w - 20, "MY SCORE : %4d", my_score);
    
    attron(COLOR_PAIR(5)); // 상대 점수는 다른 색상
    mvprintw(cy - 1, cx + map_w - 20, "OPP SCORE: %4d", opp_score);
    attroff(COLOR_PAIR(5));
    
    if (cur_delay < BASE_DELAY) 
        mvprintw(cy - 1, cx, "!! SPEED UP !!");
    attroff(COLOR_PAIR(4) | A_BOLD);

    // 2. 테두리 (맵 축소 시 같이 작아짐)
    attron(COLOR_PAIR(3));
    for(int y=0; y<map_h; y++) {
        for(int x=0; x<map_w; x++) {
            if(y==0 || y==map_h-1 || x==0 || x==map_w-1)
                mvaddch(cy+y, cx+x, ACS_CKBOARD); 
        }
    }
    attroff(COLOR_PAIR(3));

    // 3. 뱀 & 먹이
    if (game_state == PLAYING) {
        // 먹이
        attron(COLOR_PAIR(2) | A_BOLD);
        mvaddch(cy+food.y, cx+food.x, '@');
        attroff(COLOR_PAIR(2) | A_BOLD);

        attron(COLOR_PAIR(1));
        // 몸통 먼저 그리기
        for(int i=1; i<snake_len; i++)
            mvaddch(cy+snake[i].y, cx+snake[i].x, 'o');
        
        // 머리 나중에 그리기 (겹칠 경우 머리가 위로)
        attron(A_BOLD);
        mvaddch(cy+snake[0].y, cx+snake[0].x, 'O');
        attroff(A_BOLD);
        attroff(COLOR_PAIR(1));
    }
    refresh();
}

void draw_countdown() {
    for(int i=3; i>0; i--) {
        clear();
        attron(COLOR_PAIR(4) | A_BOLD);
        mvprintw(LINES/2, COLS/2, "%d", i);
        attroff(COLOR_PAIR(4) | A_BOLD);
        refresh();
        sleep(1);
    }
    clear();
    attron(COLOR_PAIR(2) | A_BOLD);
    mvprintw(LINES/2, COLS/2 - 2, "GO!");
    attroff(COLOR_PAIR(2) | A_BOLD);
    refresh();
    usleep(500000);
}

void draw_result() {
    clear();
    int cy = LINES/2;
    int cx = COLS/2;

    attron(A_BOLD);
    mvprintw(cy-4, cx-10, "=== GAME OVER ===");
    mvprintw(cy-2, cx-10, "MY SCORE  : %d", final_my);
    mvprintw(cy-1, cx-10, "OPP SCORE : %d", final_opp);

    char *res = (final_my > final_opp) ? "YOU WIN!" : (final_my < final_opp) ? "YOU LOSE..." : "DRAW!";
    attron(COLOR_PAIR(2));
    mvprintw(cy+1, cx-5, "%s", res);
    attroff(COLOR_PAIR(2));

    mvprintw(cy+3, cx-12, "Play Again? (Y / Q)");
    attroff(A_BOLD);
    refresh();
}

// 수신 스레드
void *recv_thread(void *arg) {
    Packet pkt;
    while (read(sock, &pkt, sizeof(Packet)) > 0) {
        pthread_mutex_lock(&mutx);
        switch(pkt.type) {
            case MSG_START:
                game_state = COUNTDOWN;
                break;
            case MSG_SCORE:
                opp_score = pkt.score;
                if (opp_score >= 100 && !shrink_flags[0]) {
                    map_w = (int)(map_w * 0.9); map_h = (int)(map_h * 0.9);
                    shrink_flags[0] = 1;
                }
                if (opp_score >= 200 && !shrink_flags[1]) {
                    map_w = (int)(map_w * 0.9); map_h = (int)(map_h * 0.9);
                    shrink_flags[1] = 1;
                }
                if (opp_score >= 300 && !shrink_flags[2]) {
                    map_w = (int)(map_w * 0.9); map_h = (int)(map_h * 0.9);
                    shrink_flags[2] = 1;
                }
                break;
            case MSG_ATTACK_SPD:
                cur_delay /= 2;
                break;
            case MSG_DEAD:
                opp_score = pkt.score;
                break;
            case MSG_RESULT:
                final_my = pkt.score;
                final_opp = pkt.opp_score;
                game_state = RESULT;
                break;
        }
        pthread_mutex_unlock(&mutx);
    }
    return NULL;
}

void send_packet(int type, int val) {
    Packet p = {type, val, 0};
    write(sock, &p, sizeof(Packet));
}

void init_ui() {
    initscr();
    start_color();
    cbreak();
    noecho();
    curs_set(0);
    keypad(stdscr, TRUE);
    
    // [수정됨] 여기에 nodelay를 추가하여 초기 실행 시에도 Non-blocking 모드로 동작하게 함
    nodelay(stdscr, TRUE); 

    init_pair(1, COLOR_GREEN, COLOR_BLACK);
    init_pair(2, COLOR_RED, COLOR_BLACK);
    init_pair(3, COLOR_CYAN, COLOR_BLACK);
    init_pair(4, COLOR_YELLOW, COLOR_BLACK);
    init_pair(5, COLOR_MAGENTA, COLOR_BLACK);
}

void init_game_data() {
    pthread_mutex_lock(&mutx);
    my_score = 0; opp_score = 0;
    map_w = INIT_WIDTH; map_h = INIT_HEIGHT;
    cur_delay = BASE_DELAY;
    snake_len = 3;
    snake[0].x = map_w/2; snake[0].y = map_h/2;
    for(int i=1; i<snake_len; i++) {
        snake[i].x = snake[i-1].x - 1;
        snake[i].y = snake[0].y;
    }
    food.x = rand()%(map_w-2) + 1;
    food.y = rand()%(map_h-2) + 1;
    memset(shrink_flags, 0, sizeof(shrink_flags));
    memset(eat_times, 0, sizeof(eat_times));
    pthread_mutex_unlock(&mutx);
}
