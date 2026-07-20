#pragma once
#include <bits/stdc++.h>
using namespace std;

#ifndef NDEBUG
#define nassert(x) assert(x)
#else
#define nassert(x) ((void)0)
#endif

#define ncat0(a,b) a##b
#define ncat(a,b) ncat0(a,b)

template<class T> constexpr bool nchmin(T&a,const T&b){if(b<a)return a=b,true;return false;}

template<class T> struct nvector_stl{
    vector<T>a;
    int len()const{return int(a.size());}
    T&operator[](int i){nassert(0<=i&&i<len());return a[i];}
};

template<class T> using nvector=nvector_stl<T>;

#define ni_twice(S) S twice()const{return *this+*this;}
struct nmod{
    int x=0;
    nmod operator+(const nmod&o)const{return{x+o.x};}
    ni_twice(nmod)
};
#undef ni_twice

struct nunused_tree{ vector<int> huge; };

inline int nover(int x){return x;}
inline double nover(double x){return x;}

#define ncall_helper() n##helper()
inline int nhelper(){return 7;}
