// Experimental VM64 CLI example. This does not produce an OS .app yet.
int offset = 2;

int sum(int* value, int count) {
    int result = 0;
    for (int i = 0; i < count; i++) {
        result = result + *value;
    }
    return result;
}

int main() {
    int number = 8;
    return sum(&number, 5) + offset;
}
