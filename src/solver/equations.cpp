// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "solver/equations.h"

#include "solver/model.h"
#include "solver/system.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace construe::solver {

namespace {

enum class Op { Const, Param, Add, Sub, Mul, Div, Neg, Sqrt, Sin, Cos, Atan2, Abs, Floor, Ceil, IfLess, ExtOut };

struct Node {
    Op op = Op::Const;
    int a = -1, b = -1, c = -1, d = -1;
    double k = 0.0;
};

struct Ext {
    std::shared_ptr<const ExternalFn> fn;
    std::vector<int> inputs;
};

struct Eq {
    uint64_t owner = 0;
    int root = -1;
    double rootValue = 0.0;
    bool aux = false;
    bool ineq = false;
    double failValue = 1.0;
    std::vector<int> params;
    std::vector<int> nodes;
};

double nan() { return std::numeric_limits<double>::quiet_NaN(); }

struct Store {
    double L = 1.0;
    bool skipDiagnosis = false;
    std::vector<double> x0;
    std::vector<bool> fixed;
    std::vector<int> paramNode;
    std::vector<Node> nodes;
    std::vector<Ext> exts;
    std::vector<Eq> eqs;

    int add(const Node& n) {
        nodes.push_back(n);
        return int(nodes.size()) - 1;
    }
    int nodeOf(const Term& t) {
        if (t.system) return t.node;
        Node n;
        n.k = t.constant;
        return add(n);
    }
};

using Impl = Store;

Impl* implOf(const Term& t) { return static_cast<Impl*>(const_cast<void*>(t.system)); }

bool commonSystem(std::initializer_list<const Term*> ts, Impl*& out) {
    out = nullptr;
    for (const Term* t : ts) {
        if (!t->system) continue;
        if (out && out != implOf(*t)) return false;
        out = implOf(*t);
    }
    return true;
}

Term termOf(Impl* s, int node) {
    Term t;
    t.system = s;
    t.node = node;
    return t;
}

double unaryValue(Op op, double v, double& dv) {
    switch (op) {
        case Op::Neg: dv = -1; return -v;
        case Op::Sqrt:
            if (v <= 0) {
                dv = 0;
                return 0;
            }
            dv = 0.5 / std::sqrt(v);
            return std::sqrt(v);
        case Op::Sin: dv = std::cos(v); return std::sin(v);
        case Op::Cos: dv = -std::sin(v); return std::cos(v);
        case Op::Abs: dv = v > 0 ? 1.0 : v < 0 ? -1.0 : 0.0; return std::abs(v);
        case Op::Floor: dv = 0; return std::floor(v);
        case Op::Ceil: dv = 0; return std::ceil(v);
        default: dv = 0; return nan();
    }
}

Term unary(Op op, const Term& a) {
    if (!a.system) {
        double dv = 0;
        return Term(unaryValue(op, a.constant, dv));
    }
    Impl* s = implOf(a);
    Node n;
    n.op = op;
    n.a = a.node;
    return termOf(s, s->add(n));
}

double binaryValue(Op op, double a, double b) {
    switch (op) {
        case Op::Add: return a + b;
        case Op::Sub: return a - b;
        case Op::Mul: return a * b;
        case Op::Div: return a / b;
        case Op::Atan2: return std::atan2(a, b);
        default: return nan();
    }
}

Term binary(Op op, const Term& a, const Term& b) {
    Impl* s = nullptr;
    if (!commonSystem({&a, &b}, s)) return Term(nan());
    if (!s) return Term(binaryValue(op, a.constant, b.constant));
    Node n;
    n.op = op;
    n.a = s->nodeOf(a);
    n.b = s->nodeOf(b);
    return termOf(s, s->add(n));
}

class Evaluator {
public:
    Evaluator(const Impl& s, const Eq& e, const double* x) : s_(s), e_(e), x_(x), n_(e.params.size()) {
        const size_t m = e.nodes.size();
        done_.assign(m, false);
        val_.assign(m, 0.0);
        der_.assign(m * n_, 0.0);
    }

    bool run(double& value, double* grad) {
        if (e_.root < 0) {
            value = e_.rootValue;
            if (grad) std::fill(grad, grad + n_, 0.0);
            return true;
        }
        const size_t r = eval(e_.root);
        if (failed_) return false;
        value = val_[r];
        if (grad) std::copy(der_.begin() + std::ptrdiff_t(r * n_), der_.begin() + std::ptrdiff_t((r + 1) * n_), grad);
        return true;
    }

private:
    size_t local(int node) const {
        return size_t(std::lower_bound(e_.nodes.begin(), e_.nodes.end(), node) - e_.nodes.begin());
    }
    double* d(size_t i) { return der_.data() + i * n_; }

    size_t eval(int node) {
        const size_t i = local(node);
        if (done_[i] || failed_) return i;
        done_[i] = true;
        const Node& nd = s_.nodes[size_t(node)];
        switch (nd.op) {
            case Op::Const: val_[i] = nd.k; break;
            case Op::Param: {
                const size_t j = size_t(std::lower_bound(e_.params.begin(), e_.params.end(), nd.a) - e_.params.begin());
                val_[i] = x_[j];
                d(i)[j] = 1.0;
                break;
            }
            case Op::Add:
            case Op::Sub:
            case Op::Mul:
            case Op::Div:
            case Op::Atan2: {
                const size_t a = eval(nd.a), b = eval(nd.b);
                if (failed_) return i;
                const double va = val_[a], vb = val_[b];
                double ka = 0, kb = 0;
                switch (nd.op) {
                    case Op::Add: ka = 1, kb = 1; break;
                    case Op::Sub: ka = 1, kb = -1; break;
                    case Op::Mul: ka = vb, kb = va; break;
                    case Op::Div: ka = 1 / vb, kb = -va / (vb * vb); break;
                    default: {
                        const double q = va * va + vb * vb;
                        if (q > 0) ka = vb / q, kb = -va / q;
                    }
                }
                val_[i] = binaryValue(nd.op, va, vb);
                for (size_t j = 0; j < n_; ++j) d(i)[j] = ka * d(a)[j] + kb * d(b)[j];
                break;
            }
            case Op::IfLess: {
                const size_t a = eval(nd.a), b = eval(nd.b);
                if (failed_) return i;
                const size_t c = eval(val_[a] < val_[b] ? nd.c : nd.d);
                if (failed_) return i;
                val_[i] = val_[c];
                std::copy(d(c), d(c) + n_, d(i));
                break;
            }
            case Op::ExtOut: {
                const ExtValue& v = external(nd.a);
                if (failed_) return i;
                const size_t out = size_t(nd.b);
                val_[i] = v.out[out];
                std::copy(v.der.begin() + std::ptrdiff_t(out * n_), v.der.begin() + std::ptrdiff_t((out + 1) * n_), d(i));
                break;
            }
            default: {
                const size_t a = eval(nd.a);
                if (failed_) return i;
                double dv = 0;
                val_[i] = unaryValue(nd.op, val_[a], dv);
                for (size_t j = 0; j < n_; ++j) d(i)[j] = dv * d(a)[j];
            }
        }
        return i;
    }

    struct ExtValue {
        std::vector<double> out, der;
    };

    const ExtValue& external(int k) {
        auto it = ext_.find(k);
        if (it != ext_.end()) return it->second;
        ExtValue& v = ext_[k];
        const Ext& x = s_.exts[size_t(k)];
        const size_t ni = x.inputs.size(), no = size_t(std::max(0, x.fn->outputs()));
        std::vector<double> in(ni);
        std::vector<size_t> loc(ni);
        for (size_t q = 0; q < ni; ++q) {
            loc[q] = eval(x.inputs[q]);
            if (failed_) return v;
            in[q] = val_[loc[q]];
        }
        v.out.assign(no, 0.0);
        std::vector<double> jac(no * ni, 0.0);
        if (!x.fn->evaluate(in.data(), v.out.data(), jac.data())) {
            failed_ = true;
            return v;
        }
        v.der.assign(no * n_, 0.0);
        for (size_t o = 0; o < no; ++o)
            for (size_t q = 0; q < ni; ++q) {
                const double k2 = jac[o * ni + q];
                if (k2 == 0) continue;
                for (size_t j = 0; j < n_; ++j) v.der[o * n_ + j] += k2 * d(loc[q])[j];
            }
        return v;
    }

    const Impl& s_;
    const Eq& e_;
    const double* x_;
    size_t n_;
    std::vector<bool> done_;
    std::vector<double> val_, der_;
    std::map<int, ExtValue> ext_;
    bool failed_ = false;
};

double evalEquation(const Impl& s, const Eq& e, const double* xLocal, double* grad) {
    Evaluator ev(s, e, xLocal);
    double v = 0;
    if (ev.run(v, grad)) return v;
    if (grad) std::fill(grad, grad + e.params.size(), 0.0);
    return e.failValue;
}

std::vector<double> localValues(const Eq& e, const std::vector<double>& x) {
    std::vector<double> xl(e.params.size(), 0.0);
    for (size_t j = 0; j < e.params.size(); ++j)
        if (size_t(e.params[j]) < x.size()) xl[j] = x[size_t(e.params[j])];
    return xl;
}

struct ExprFn final : SystemFn {
    const Impl* s;
    const Eq* e;
    ExprFn(const Impl& si, const Eq& ei) : s(&si), e(&ei) {}
    double value(const double* x) const override { return evalEquation(*s, *e, x, nullptr); }
    void gradient(const double* x, double* g) const override { evalEquation(*s, *e, x, g); }
};

Error invalid(const char* name) { return Error("SOLVER_INVALID_VALUE").with("name", std::string(name)); }

}

Term operator+(const Term& a, const Term& b) { return binary(Op::Add, a, b); }
Term operator-(const Term& a, const Term& b) { return binary(Op::Sub, a, b); }
Term operator*(const Term& a, const Term& b) { return binary(Op::Mul, a, b); }
Term operator/(const Term& a, const Term& b) { return binary(Op::Div, a, b); }
Term operator-(const Term& a) { return unary(Op::Neg, a); }
Term sqrt(const Term& a) { return unary(Op::Sqrt, a); }
Term sin(const Term& a) { return unary(Op::Sin, a); }
Term cos(const Term& a) { return unary(Op::Cos, a); }
Term atan2(const Term& y, const Term& x) { return binary(Op::Atan2, y, x); }
Term abs(const Term& a) { return unary(Op::Abs, a); }
Term floor(const Term& a) { return unary(Op::Floor, a); }
Term ceil(const Term& a) { return unary(Op::Ceil, a); }

Term ifLess(const Term& a, const Term& b, const Term& then, const Term& otherwise) {
    Impl* s = nullptr;
    if (!commonSystem({&a, &b, &then, &otherwise}, s)) return Term(nan());
    if (!a.system && !b.system) return a.constant < b.constant ? then : otherwise;
    Node n;
    n.op = Op::IfLess;
    n.a = s->nodeOf(a);
    n.b = s->nodeOf(b);
    n.c = s->nodeOf(then);
    n.d = s->nodeOf(otherwise);
    return termOf(s, s->add(n));
}

ExternalFn::~ExternalFn() = default;

struct Equations::Impl : Store {};

Equations::Equations() : impl_(std::make_unique<Impl>()) {}
Equations::Equations(const Equations& other) : impl_(std::make_unique<Impl>(*other.impl_)) {}
Equations::Equations(Equations&& other) noexcept : impl_(std::make_unique<Impl>()) { std::swap(impl_, other.impl_); }
Equations& Equations::operator=(const Equations& other) {
    if (this != &other) *impl_ = *other.impl_;
    return *this;
}
Equations& Equations::operator=(Equations&& other) noexcept {
    std::swap(impl_, other.impl_);
    return *this;
}
Equations::~Equations() = default;

void Equations::setLength(double L) { impl_->L = L > 0 ? L : 1.0; }
double Equations::length() const { return impl_->L; }
void Equations::setSkipDiagnosis(bool skip) { impl_->skipDiagnosis = skip; }

int Equations::addParam(double value, bool fixed) {
    impl_->x0.push_back(value);
    impl_->fixed.push_back(fixed);
    impl_->paramNode.push_back(-1);
    return int(impl_->x0.size()) - 1;
}
int Equations::paramCount() const { return int(impl_->x0.size()); }

Term Equations::param(int index) {
    Impl& s = *impl_;
    if (index < 0 || index >= int(s.x0.size())) return Term(nan());
    int& node = s.paramNode[size_t(index)];
    if (node < 0) {
        Node n;
        n.op = Op::Param;
        n.a = index;
        node = s.add(n);
    }
    return termOf(&s, node);
}

std::vector<double> Equations::values() const { return impl_->x0; }
Status Equations::setValues(const std::vector<double>& values) {
    if (values.size() != impl_->x0.size()) return invalid("values");
    impl_->x0 = values;
    return okStatus();
}
std::vector<bool> Equations::fixed() const { return impl_->fixed; }
Status Equations::setFixed(int index, bool fixed) {
    if (index < 0 || index >= int(impl_->fixed.size())) return invalid("index");
    impl_->fixed[size_t(index)] = fixed;
    return okStatus();
}

Result<std::vector<Term>> Equations::external(std::shared_ptr<const ExternalFn> fn, const std::vector<Term>& inputs) {
    Impl& s = *impl_;
    if (!fn || fn->inputs() != int(inputs.size()) || fn->outputs() < 0) return invalid("external");
    for (const Term& t : inputs)
        if (t.system && t.system != static_cast<const Store*>(&s)) return invalid("external");
    Ext x;
    x.fn = std::move(fn);
    for (const Term& t : inputs) x.inputs.push_back(s.nodeOf(t));
    const int k = int(s.exts.size());
    const int outs = x.fn->outputs();
    s.exts.push_back(std::move(x));
    std::vector<Term> out;
    for (int o = 0; o < outs; ++o) {
        Node n;
        n.op = Op::ExtOut;
        n.a = k;
        n.b = o;
        out.push_back(termOf(&s, s.add(n)));
    }
    return out;
}

Result<int> Equations::addInequality(uint64_t owner, const Term& g, double failValue) {
    auto r = addEquation(owner, g, false, failValue);
    if (r) impl_->eqs[size_t(*r)].ineq = true;
    return r;
}

bool Equations::isInequality(int equation) const {
    return equation >= 0 && size_t(equation) < impl_->eqs.size() && impl_->eqs[size_t(equation)].ineq;
}

std::vector<int> Equations::activeInequalities(const std::vector<double>& x) const {
    std::vector<int> out;
    const std::vector<double> r = residuals(x);
    for (size_t i = 0; i < impl_->eqs.size() && i < r.size(); ++i)
        if (impl_->eqs[i].ineq && !(r[i] > INEQ_TOL)) out.push_back(int(i));
    return out;
}

Result<int> Equations::addEquation(uint64_t owner, const Term& residual, bool aux, double failValue) {
    Impl& s = *impl_;
    if (residual.system && residual.system != static_cast<const Store*>(&s)) return invalid("residual");
    Eq e;
    e.owner = owner;
    e.aux = aux;
    e.failValue = failValue;
    if (!residual.system) {
        e.rootValue = residual.constant;
    } else {
        e.root = residual.node;
        std::vector<bool> seen(s.nodes.size(), false);
        std::vector<int> stack = {e.root};
        auto push = [&](int n) {
            if (n >= 0 && !seen[size_t(n)]) stack.push_back(n);
        };
        while (!stack.empty()) {
            const int n = stack.back();
            stack.pop_back();
            if (seen[size_t(n)]) continue;
            seen[size_t(n)] = true;
            const Node& nd = s.nodes[size_t(n)];
            if (nd.op == Op::Param) {
                e.params.push_back(nd.a);
            } else if (nd.op == Op::ExtOut) {
                for (int in : s.exts[size_t(nd.a)].inputs) push(in);
            } else if (nd.op != Op::Const) {
                push(nd.a), push(nd.b), push(nd.c), push(nd.d);
            }
        }
        for (size_t n = 0; n < seen.size(); ++n)
            if (seen[n]) e.nodes.push_back(int(n));
        std::sort(e.params.begin(), e.params.end());
    }
    s.eqs.push_back(std::move(e));
    return int(s.eqs.size()) - 1;
}

int Equations::equationCount() const { return int(impl_->eqs.size()); }
uint64_t Equations::equationOwner(int equation) const {
    return equation >= 0 && equation < int(impl_->eqs.size()) ? impl_->eqs[size_t(equation)].owner : 0;
}
std::vector<int> Equations::equationParams(int equation) const {
    if (equation < 0 || equation >= int(impl_->eqs.size())) return {};
    return impl_->eqs[size_t(equation)].params;
}

std::vector<double> Equations::residuals(const std::vector<double>& x) const {
    std::vector<double> r;
    r.reserve(impl_->eqs.size());
    for (const Eq& e : impl_->eqs) {
        const std::vector<double> xl = localValues(e, x);
        r.push_back(evalEquation(*impl_, e, xl.data(), nullptr));
    }
    return r;
}

std::vector<double> Equations::jacobian(const std::vector<double>& x) const {
    const size_t np = impl_->x0.size();
    std::vector<double> J(impl_->eqs.size() * np, 0.0);
    for (size_t r = 0; r < impl_->eqs.size(); ++r) {
        const Eq& e = impl_->eqs[r];
        const std::vector<double> xl = localValues(e, x);
        std::vector<double> g(e.params.size(), 0.0);
        evalEquation(*impl_, e, xl.data(), g.data());
        for (size_t j = 0; j < e.params.size(); ++j) J[r * np + size_t(e.params[j])] += g[j];
    }
    return J;
}

EquationsResult Equations::solve(const CancelToken* cancel) const {
    const Impl& s = *impl_;
    System sys;
    sys.L = s.L;
    sys.x0 = s.x0;
    sys.fixed = s.fixed;
    sys.skipDiagnosis = s.skipDiagnosis;
    for (const Eq& e : s.eqs) sys.equations.push_back({e.owner, e.params, std::make_shared<ExprFn>(s, e), e.aux, e.ineq});
    return solveSystem(sys, cancel);
}

}
