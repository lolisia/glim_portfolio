#include "vision/GMM.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>

namespace mypaint::vision {

namespace {

constexpr double kCovEpsilon = 0.01;
constexpr double kTwoPiPowThreeHalves = 15.749609945722419; // (2 * pi)^(3/2)
constexpr double kMinProbability = 1e-12;
constexpr double kMinDet = 1e-12;

double Determinant3x3(const double m[3][3]) noexcept {
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
         - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
         + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}

void Invert3x3(const double m[3][3], double det, double inv[3][3]) noexcept {
    const double invDet = 1.0 / det;
    inv[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) * invDet;
    inv[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * invDet;
    inv[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * invDet;

    inv[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) * invDet;
    inv[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * invDet;
    inv[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * invDet;

    inv[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) * invDet;
    inv[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * invDet;
    inv[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * invDet;
}

double SquaredDistance3(const std::array<double, 3>& a, const std::array<double, 3>& b) noexcept {
    const double d0 = a[0] - b[0];
    const double d1 = a[1] - b[1];
    const double d2 = a[2] - b[2];
    return d0 * d0 + d1 * d1 + d2 * d2;
}

} // namespace

GMM::GMM() noexcept {
    for (auto& comp : m_components) {
        SetDefaultRegularizedIdentity(comp);
    }
}

void GMM::SetDefaultRegularizedIdentity(Component& comp) noexcept {
    comp.weight = 0.0;
    for (int i = 0; i < 3; ++i) {
        comp.mean[i] = 0.0;
        for (int j = 0; j < 3; ++j) {
            comp.cov[i][j] = (i == j) ? kCovEpsilon : 0.0;
            comp.invCov[i][j] = (i == j) ? (1.0 / kCovEpsilon) : 0.0;
        }
    }
    comp.det = kCovEpsilon * kCovEpsilon * kCovEpsilon;
}

void GMM::InitWithKMeansPP(const std::vector<std::array<double, 3>>& samples, uint32_t seed) {
    if (samples.empty()) {
        BeginLearning();
        EndLearning();
        return;
    }

    const size_t n = samples.size();
    const size_t effectiveK = (std::min)(static_cast<size_t>(kComponents), n);

    std::mt19937 rng(seed);
    std::array<std::array<double, 3>, kComponents> centers{};

    std::uniform_int_distribution<size_t> firstDist(0, n - 1);
    centers[0] = samples[firstDist(rng)];

    std::vector<double> minSqDist(n, (std::numeric_limits<double>::max)());

    for (size_t c = 1; c < effectiveK; ++c) {
        double totalDist = 0.0;
        for (size_t i = 0; i < n; ++i) {
            const double d2 = SquaredDistance3(samples[i], centers[c - 1]);
            if (d2 < minSqDist[i]) {
                minSqDist[i] = d2;
            }
            totalDist += minSqDist[i];
        }

        if (totalDist <= 0.0 || !std::isfinite(totalDist)) {
            centers[c] = samples[c % n];
            continue;
        }

        std::uniform_real_distribution<double> probDist(0.0, totalDist);
        const double threshold = probDist(rng);
        double cumulative = 0.0;
        size_t chosen = n - 1;
        for (size_t i = 0; i < n; ++i) {
            cumulative += minSqDist[i];
            if (cumulative >= threshold) {
                chosen = i;
                break;
            }
        }
        centers[c] = samples[chosen];
    }

    std::vector<int> assignments(n, 0);
    constexpr int kMaxLloydIters = 10;

    for (int iter = 0; iter < kMaxLloydIters; ++iter) {
        bool changed = false;
        std::array<std::array<double, 3>, kComponents> newSums{};
        std::array<size_t, kComponents> counts{};
        double maxAssignedDist = -1.0;
        size_t farthestSample = 0;

        for (size_t i = 0; i < n; ++i) {
            int bestComp = 0;
            double bestDist = SquaredDistance3(samples[i], centers[0]);
            for (size_t c = 1; c < effectiveK; ++c) {
                const double d2 = SquaredDistance3(samples[i], centers[c]);
                if (d2 < bestDist) {
                    bestDist = d2;
                    bestComp = static_cast<int>(c);
                }
            }
            if (assignments[i] != bestComp) {
                assignments[i] = bestComp;
                changed = true;
            }
            if (bestDist > maxAssignedDist) {
                maxAssignedDist = bestDist;
                farthestSample = i;
            }
            const size_t bc = static_cast<size_t>(bestComp);
            newSums[bc][0] += samples[i][0];
            newSums[bc][1] += samples[i][1];
            newSums[bc][2] += samples[i][2];
            ++counts[bc];
        }

        for (size_t c = 0; c < effectiveK; ++c) {
            if (counts[c] > 0) {
                const double invCount = 1.0 / static_cast<double>(counts[c]);
                centers[c][0] = newSums[c][0] * invCount;
                centers[c][1] = newSums[c][1] * invCount;
                centers[c][2] = newSums[c][2] * invCount;
            } else {
                centers[c] = samples[farthestSample];
            }
        }

        if (!changed && iter > 0) {
            break;
        }
    }

    BeginLearning();
    for (size_t i = 0; i < n; ++i) {
        AddSample(assignments[i], samples[i][0], samples[i][1], samples[i][2]);
    }
    EndLearning();
}

void GMM::BeginLearning() {
    for (int c = 0; c < kComponents; ++c) {
        const size_t idx = static_cast<size_t>(c);
        m_sums[idx] = {0.0, 0.0, 0.0};
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) {
                m_prods[idx][i][j] = 0.0;
            }
        }
        m_counts[idx] = 0;
    }
    m_totalSamples = 0;
}

void GMM::AddSample(int comp, double r, double g, double b) {
    if (comp < 0 || comp >= kComponents) {
        return;
    }
    if (!std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b)) {
        return;
    }

    const size_t idx = static_cast<size_t>(comp);
    const double v[3] = {r, g, b};
    for (int i = 0; i < 3; ++i) {
        m_sums[idx][i] += v[i];
        for (int j = 0; j < 3; ++j) {
            m_prods[idx][i][j] += v[i] * v[j];
        }
    }
    ++m_counts[idx];
    ++m_totalSamples;
}

void GMM::EndLearning() {
    for (int c = 0; c < kComponents; ++c) {
        const size_t idx = static_cast<size_t>(c);
        Component& comp = m_components[idx];
        const size_t count = m_counts[idx];

        if (count == 0 || m_totalSamples == 0) {
            SetDefaultRegularizedIdentity(comp);
            continue;
        }

        const double invN = 1.0 / static_cast<double>(count);
        comp.weight = static_cast<double>(count) / static_cast<double>(m_totalSamples);

        for (int i = 0; i < 3; ++i) {
            comp.mean[i] = m_sums[idx][i] * invN;
        }

        for (int i = 0; i < 3; ++i) {
            for (int j = i; j < 3; ++j) {
                double val = m_prods[idx][i][j] * invN - comp.mean[i] * comp.mean[j];
                if (i == j) {
                    val = (std::max)(0.0, val) + kCovEpsilon;
                }
                comp.cov[i][j] = val;
                comp.cov[j][i] = val;
            }
        }

        double det = Determinant3x3(comp.cov);
        if (!(det > kMinDet) || !std::isfinite(det)) {
            // Fallback to safe regularized diagonal covariance if numerical cancellation occurred
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    if (i != j) {
                        comp.cov[i][j] = 0.0;
                    } else {
                        comp.cov[i][i] = (std::max)(kCovEpsilon, comp.cov[i][i]);
                    }
                }
            }
            det = Determinant3x3(comp.cov);
        }

        comp.det = det;
        Invert3x3(comp.cov, det, comp.invCov);
    }
}

double GMM::ComponentMahalanobis(const Component& comp, double r, double g, double b) noexcept {
    const double d0 = r - comp.mean[0];
    const double d1 = g - comp.mean[1];
    const double d2 = b - comp.mean[2];

    const double q0 = comp.invCov[0][0] * d0 + comp.invCov[0][1] * d1 + comp.invCov[0][2] * d2;
    const double q1 = comp.invCov[1][0] * d0 + comp.invCov[1][1] * d1 + comp.invCov[1][2] * d2;
    const double q2 = comp.invCov[2][0] * d0 + comp.invCov[2][1] * d1 + comp.invCov[2][2] * d2;

    const double m = d0 * q0 + d1 * q1 + d2 * q2;
    return (m > 0.0 && std::isfinite(m)) ? m : 0.0;
}

double GMM::ComponentPdf(const Component& comp, double r, double g, double b) noexcept {
    if (comp.det <= 0.0 || !std::isfinite(comp.det)) {
        return 0.0;
    }
    const double mahal = ComponentMahalanobis(comp, r, g, b);
    const double norm = 1.0 / (kTwoPiPowThreeHalves * std::sqrt(comp.det));
    return norm * std::exp(-0.5 * mahal);
}

int GMM::MostLikelyComponent(double r, double g, double b) const noexcept {
    int bestComp = 0;
    double bestLogScore = -std::numeric_limits<double>::infinity();
    bool foundPositiveWeight = false;

    for (int c = 0; c < kComponents; ++c) {
        const Component& comp = m_components[static_cast<size_t>(c)];
        if (comp.weight <= 0.0 || comp.det <= 0.0) {
            continue;
        }
        const double mahal = ComponentMahalanobis(comp, r, g, b);
        const double logScore = std::log(comp.weight) - 0.5 * (std::log(comp.det) + mahal);
        if (!foundPositiveWeight || logScore > bestLogScore) {
            bestLogScore = logScore;
            bestComp = c;
            foundPositiveWeight = true;
        }
    }

    return bestComp;
}

double GMM::Probability(double r, double g, double b) const noexcept {
    double total = 0.0;
    for (int c = 0; c < kComponents; ++c) {
        const Component& comp = m_components[static_cast<size_t>(c)];
        if (comp.weight > 0.0) {
            total += comp.weight * ComponentPdf(comp, r, g, b);
        }
    }
    return std::isfinite(total) ? total : 0.0;
}

double GMM::NegativeLogLikelihood(double r, double g, double b) const noexcept {
    const double p = (std::max)(Probability(r, g, b), kMinProbability);
    return -std::log(p);
}

} // namespace mypaint::vision
