#include "MermaidGenerator.h"
#include <QString>

namespace nccs {

QString generateMermaidScript(const QVector<SignalingRecord>& records)
{
    QString script = "sequenceDiagram\n";
    script += "    participant Client\n";
    script += "    participant Server\n";
    
    for (const auto& rec : records) {
        QString label = rec.method;
        if (rec.statusCode > 0) {
            label = QString("%1 %2").arg(QString::number(rec.statusCode), rec.statusText.isEmpty() ? rec.method : rec.statusText);
        }
        
        if (rec.direction == "C->S") {
            script += QString("    Client->>Server: %1\n").arg(label);
        } else {
            script += QString("    Server-->>Client: %1\n").arg(label);
        }
    }
    
    if (records.isEmpty()) {
        script += "    Note over Client,Server: 等待信令记录...\n";
    }
    
    return script;
}

} // namespace nccs
