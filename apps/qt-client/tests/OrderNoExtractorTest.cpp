#include "OrderNoExtractor.h"

#include <cassert>

int main()
{
    OrderNoExtractor extractor(
        QStringLiteral("(ORDER-[A-Z0-9_-]{3,58})"));
    assert(extractor.isValid());
    assert(
        extractor.extract(
            QStringLiteral("noise ORDER-ABC-123 [99.2%]\nORDER-X1"))
        == QStringLiteral("ORDER-ABC-123"));

    OrderNoExtractor invalid(QStringLiteral("(["));
    assert(!invalid.isValid());
    assert(invalid.extract(QStringLiteral("ORDER-1")).isEmpty());
    return 0;
}
