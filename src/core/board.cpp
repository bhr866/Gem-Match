#include "board.h"
#include <random>
#include <cstdlib>
#include <cstdio>

void board::formboard() {
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dist(1, 6);
    for (int i = 0; i < size; i++) {
        for (int j = 0; j < size; j++) {
            int t;
            // 开局不许自带三连：和左边两格 / 上面两格同色就重摇
            do {
                t=dist(gen);
            } while ((j >= 2 && B[i][j - 1] == t && B[i][j - 2] == t)
                    || (i >= 2 && B[i - 1][j] == t && B[i - 2][j] == t));
            B[i][j] = t;
        }
    }
}

board::board(int n):size(n), B(n, std::vector<int>(n, 0)) {
    formboard();
}

int board::swap(int a1, int b1, int a2, int b2){
    if (a1 < 0 || b1 < 0 || a1 >= size || b1 >= size
            || a2 < 0 || b2 < 0 || a2 >= size || b2 >= size
            || (a1 == a2 && b1 == b2)) {
        return 2; // 报错2
    }
    if (std::abs(a1 - a2) + std::abs(b1 - b2) != 1) {
        return 1;
    }
    int t = B[a1][b1];
    B[a1][b1] = B[a2][b2];
    B[a2][b2] = t;
    
    return 0;
}

void board::show() const {
    for (int i = 0; i < size; i++) {
        for (int j = 0;j < size; j++) {
            std::printf("%d ", B[i][j]);
        }
        std::printf("\n");
    }
}

int board::get_size() const {
    return board::size;
}
