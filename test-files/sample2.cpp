class Calculator {
private:
    double memory;

public:
    Calculator() : memory(0.0) {}

    double add(double a, double b) {
        return a + b;
    }

    void store(double value) {
        memory = value;
    }

    double recall() const {
        return memory;
    }
};

int main() {
    Calculator calc;

    if (calc.recall() == 0.0) {
        calc.store(42.0);
    }

    while (calc.recall() > 0) {
        calc.store(calc.recall() - 1);
    }

    return 0;
}
