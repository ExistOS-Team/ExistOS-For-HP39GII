#pragma once
#include <cmath>
#include <cfloat>

// Numeric Moore-Penrose inverse for the existing finite real 1..5 matrix
// workspace. Bounded one-sided Jacobi SVD, never forms A^T A as a stored
// matrix (avoids squaring the condition number). Wide matrices transpose;
// the four Moore-Penrose identities are independently certified before
// publishing. A singular value <= 64*eps*max(rows,cols)*sigma_max is
// treated as numerical zero. No persistent allocation or user variables.
namespace calc_matrix {
constexpr unsigned limit=5;
inline bool inverse(const double (&a)[limit][limit],unsigned rows,unsigned cols,
                    double (&out)[limit][limit]) {
    if(!rows||!cols||rows>limit||cols>limit)return false;
    double scale=0;
    for(unsigned i=0;i<rows;++i)for(unsigned j=0;j<cols;++j){
        if(!std::isfinite(a[i][j]))return false;
        scale=fmax(scale,fabs(a[i][j]));
    }
    for(unsigned i=0;i<limit;++i)for(unsigned j=0;j<limit;++j)out[i][j]=0;
    if(scale==0)return true;
    const bool wide=rows<cols;
    const unsigned m=wide?cols:rows,n=wide?rows:cols;
    double b[limit][limit]={},v[limit][limit]={},p[limit][limit]={};
    for(unsigned i=0;i<m;++i)for(unsigned j=0;j<n;++j)b[i][j]=(wide?a[j][i]:a[i][j])/scale;
    for(unsigned i=0;i<n;++i)v[i][i]=1;
    bool converged=false;
    for(unsigned sweep=0;sweep<64;++sweep){
        bool changed=false;
        for(unsigned j=0;j<n;++j)for(unsigned k=j+1;k<n;++k){
            double aa=0,bb=0,ab=0;
            for(unsigned i=0;i<m;++i){aa+=b[i][j]*b[i][j];bb+=b[i][k]*b[i][k];ab+=b[i][j]*b[i][k];}
            if(aa==0||bb==0||fabs(ab)<=16*DBL_EPSILON*sqrt(aa*bb))continue;
            const double tau=(bb-aa)/(2*ab);
            const double t=copysign(1.0,tau)/(fabs(tau)+hypot(1.0,tau));
            const double c=1/sqrt(1+t*t),s=c*t;
            if(s==0)continue;
            for(unsigned i=0;i<m;++i){const double x=b[i][j],y=b[i][k];b[i][j]=c*x-s*y;b[i][k]=s*x+c*y;}
            for(unsigned i=0;i<n;++i){const double x=v[i][j],y=v[i][k];v[i][j]=c*x-s*y;v[i][k]=s*x+c*y;}
            changed=true;
        }
        if(!changed){converged=true;break;}
    }
    if(!converged)return false;
    double sigma[limit]={},largest=0;
    for(unsigned k=0;k<n;++k){for(unsigned i=0;i<m;++i)sigma[k]+=b[i][k]*b[i][k];sigma[k]=sqrt(sigma[k]);largest=fmax(largest,sigma[k]);}
    const double cutoff=64*DBL_EPSILON*m*largest;
    for(unsigned k=0;k<n;++k)if(sigma[k]>cutoff){
        for(unsigned i=0;i<n;++i)for(unsigned j=0;j<m;++j)
            p[i][j]+=v[i][k]*(b[j][k]/sigma[k])/sigma[k];
    }
    // p is inverse of normalized A (or its transpose). Verify A P / P A
    // are symmetric and both reconstruction identities hold. This also
    // rejects a misleading result after extreme numerical rank collapse.
    double ap[limit][limit]={},pa[limit][limit]={};
    for(unsigned i=0;i<rows;++i)for(unsigned j=0;j<rows;++j)
        for(unsigned k=0;k<cols;++k)ap[i][j]+=(a[i][k]/scale)*(wide?p[j][k]:p[k][j]);
    for(unsigned i=0;i<cols;++i)for(unsigned j=0;j<cols;++j)
        for(unsigned k=0;k<rows;++k)pa[i][j]+=(wide?p[k][i]:p[i][k])*(a[k][j]/scale);
    double maxp=0,errA=0,errP=0,errSym=0;
    for(unsigned i=0;i<cols;++i)for(unsigned j=0;j<rows;++j)maxp=fmax(maxp,fabs(wide?p[j][i]:p[i][j]));
    for(unsigned i=0;i<rows;++i)for(unsigned j=0;j<rows;++j)errSym=fmax(errSym,fabs(ap[i][j]-ap[j][i]));
    for(unsigned i=0;i<cols;++i)for(unsigned j=0;j<cols;++j)errSym=fmax(errSym,fabs(pa[i][j]-pa[j][i]));
    for(unsigned i=0;i<rows;++i)for(unsigned j=0;j<cols;++j){
        double x=0;for(unsigned k=0;k<rows;++k)x+=ap[i][k]*(a[k][j]/scale);
        errA=fmax(errA,fabs(x-a[i][j]/scale));
    }
    for(unsigned i=0;i<cols;++i)for(unsigned j=0;j<rows;++j){
        double x=0;for(unsigned k=0;k<cols;++k)x+=pa[i][k]*(wide?p[j][k]:p[k][j]);
        errP=fmax(errP,fabs(x-(wide?p[j][i]:p[i][j])));
    }
    if(!std::isfinite(maxp)||errSym>1e-7||errA>1e-7||errP>1e-7*fmax(maxp,DBL_MIN))return false;
    for(unsigned i=0;i<cols;++i)for(unsigned j=0;j<rows;++j){
        out[i][j]=(wide?p[j][i]:p[i][j])/scale;
        if(!std::isfinite(out[i][j]))return false;
    }
    return true;
}
}
