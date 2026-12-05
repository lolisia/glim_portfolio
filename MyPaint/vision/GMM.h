#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace mypaint::vision {

class GMM {
public:
    static constexpr int kComponents = 5;

    struct Component {
        double mean[3]{};
        double cov[3][3]{};
        double invCov[3][3]{};
        double det = 0.0;
        double weight = 0.0;
    };

    GMM() noexcept;

    void InitWithKMeansPP(const std::vector<std::array<double, 3>>& samples, uint32_t seed = 42);

    void BeginLearning();
    void AddSample(int comp, double r, double g, double b);
    void EndLearning();

    int MostLikelyComponent(double r, double g, double b) const noexcept;
    double Probability(double r, double g, double b) const noexcept;
    double NegativeLogLikelihood(double r, double g, double b) const noexcept;

    const Component& GetComponent(int index) const noexcept {
        return m_components[static_cast<size_t>(index)];
    }

    const std::array<Component, kComponents>& Components() const noexcept {
        return m_components;
    }

private:
    static double ComponentMahalanobis(const Component& comp, double r, double g, double b) noexcept;
    static double ComponentPdf(const Component& comp, double r, double g, double b) noexcept;
    static void SetDefaultRegularizedIdentity(Component& comp) noexcept;

    std::array<Component, kComponents> m_components{};
    std::array<std::array<double, 3>, kComponents> m_sums{};
    std::array<std::array<std::array<double, 3>, 3>, kComponents> m_prods{};
    std::array<size_t, kComponents> m_counts{};
    size_t m_totalSamples = 0;
};

} // namespace mypaint::vision
