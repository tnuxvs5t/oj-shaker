int main() {
    const std::vector<int> values{forced_value(), 21};
    return values[0] + values[1] == 42 ? 0 : 1;
}

