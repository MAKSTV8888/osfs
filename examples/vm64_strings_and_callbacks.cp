// Experimental VM64 only; this does not produce an OS .app.
typedef int (*CharScore)(char);

char* message = "OSFS";

int score(char letter) {
    if (letter == 'O') return 10;
    if (letter == 'S') return 11;
    if (letter == 'F') return 10;
    return 0;
}

int sum_chars(char* text, CharScore operation) {
    int total = 0;
    int index = 0;
    while (text[index]) {
        total = total + operation(text[index]);
        index++;
    }
    return total;
}

int main() {
    return sum_chars(message, score);
}
