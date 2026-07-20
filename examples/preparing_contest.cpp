#include "Nitori.h"

struct task {
    int difficulty;
    int id;
};

struct student {
    int ability;
    long long cost;
    int id;
};

struct contest_plan {
    int load;
    nvector<int> assignment;
};

struct cheaper_student {
    bool operator()(const student& x, const student& y) const {
        if (x.cost != y.cost) return x.cost < y.cost;
        return x.id < y.id;
    }
};

nmaybe<contest_plan> prepare_contest(
    nvector<task> tasks,
    nvector<student> students,
    long long budget
) {
    nsort(tasks, [](const task& x, const task& y) {
        return x.difficulty > y.difficulty;
    });
    nsort(students, [](const student& x, const student& y) {
        if (x.ability != y.ability) return x.ability > y.ability;
        return x.cost < y.cost;
    });

    auto feasible = [&](int load, nvector<int>* assignment) {
        nheap<student, cheaper_student> available;
        long long spent = 0;
        int j = 0;
        for (int first = 0; first < tasks.len(); first += load) {
            while (j < students.len() && students[j].ability >= tasks[first].difficulty)
                available.push(students[j++]);
            if (available.empty()) return false;
            student chosen = available.pop();
            spent += chosen.cost;
            if (spent > budget) return false;
            if (assignment)
                for (int k = first; k < min(first + load, tasks.len()); ++k)
                    (*assignment)[tasks[k].id] = chosen.id + 1;
        }
        return true;
    };

    int load = nfirst_true(1, tasks.len(), [&](int x) {
        return feasible(x, nullptr);
    }, npos);
    if (load == npos) return {};

    contest_plan plan{load, nvector<int>(tasks.len())};
    nassert(feasible(load, &plan.assignment));
    return plan;
}

int main() {
    int n, m;
    long long budget;
    nread(n, m, budget);
    nvector<task> tasks(m);
    nvector<student> students(n);
    nrep(i, m) {
        nread(tasks[i].difficulty);
        tasks[i].id = i;
    }
    nrep(i, n) nread(students[i].ability);
    nrep(i, n) {
        nread(students[i].cost);
        students[i].id = i;
    }
    auto plan = prepare_contest(move(tasks), move(students), budget);
    if (!plan) {
        nprintln("NO");
        return 0;
    }
    nprintln("YES");
    nfori(i, x, plan->assignment) {
        if (i) nout.space();
        nout << x;
    }
    nout.line();
}
