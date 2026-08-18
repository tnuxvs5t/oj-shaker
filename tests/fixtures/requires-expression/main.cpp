template <class V>
requires requires(V& value) { value.inverse(value[0]); }
constexpr int dead_constrained(V&) {
    return 9;
}

template <class A>
constexpr int kept_template(A) {
    return 7;
}

int main() {
    return kept_template(0) == 7 ? 0 : 1;
}
