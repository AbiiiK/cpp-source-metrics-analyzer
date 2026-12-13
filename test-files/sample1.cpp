#include <iostream>
#include <vector>

using namespace std;

int factorial(int n) {
    if (n <= 1) {
        return 1;
    }
    return n * factorial(n - 1);
}

int main() {
    cout << "Factorial Calculator" << endl;

    for (int i = 1; i <= 5; i++) {
        cout << i << "! = " << factorial(i) << endl; // quick output loop
    }

    try {
        vector<int> numbers = { 1, 2, 3 };
        cout << "Last element: " << numbers.at(3) << endl; // will throw
    }
    catch (const out_of_range& e) {
        cerr << "Error: " << e.what() << endl;
    }

    return 0;
}
