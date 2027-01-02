#ifndef XPARTS_H
#define XPARTS_H
#pragma once
// xparts: a model written as a list of parts. The format is described for writers in xparts_format.md.
//
// The file is an xtextfile text file with these records, in this order. Profile, Path, Arg and Repeat may be left out
// when the model has none (a record written with a count of 0 has its header line only, no column line):
//
//   [ Parts : 1 ]     Name:s Version:d Size:sss Triangles:d       the whole: its promised size (formulas, metres, +-5 mm; "0" = not checked) and its triangle budget (0 = none)
//   [ Param : n ]     Name:s Value:f Min:f Max:f Help:s           the numbers a person may change: the editor's sliders
//   [ Material : n ]  Name:s Path:s
//   [ Profile : n ]   Name:s R:s Y:s                              the outline of a turned shape, point after point, both 0..1
//   [ Path : n ]      Name:s Point:sss                            the centre line of a tube, point after point, metres from the part's Pos
//   [ Part : n ]      Name:s Shape:s Size:sss Pos:sss Rot:sss Mirror:s On:s Material:s
//   [ Arg : n ]       Part:s Name:s Value:s                       what only some shapes have: sides, top, profile, sweep, path, bend, if; and cuts: the parts this one is taken out of
//   [ Repeat : n ]    Part:s Count:s Step:sss Turn:s              copies in a row (Step) and / or round the Y axis (Turn degrees each)
//
// Use:   xparts::source S;  if( auto E = xparts::Load(S, Path); !E.empty() ) ...
//        xparts::model  M = xparts::Evaluate(S);        // or Evaluate(S, {{"width", 2.0f}}) for a slider
//        if( M.m_Errors.empty() ) xparts::Build(S, M, Geom);

#include <cmath>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <cctype>
#include <cstdlib>
#include <vector>
#include <array>
#include <format>
#include <algorithm>
#include <cstring>
#include <cstdint>
#include <unordered_map>
#include <functional>
#include <filesystem>
#include <chrono>

namespace xparts
{
    inline constexpr float touch_tolerance_v = 0.001f;      // 1 mm: closer than this is touching
    inline constexpr float size_tolerance_v  = 0.005f;      // 5 mm: the whole may differ this much from the promised size
    inline constexpr float pi_v              = 3.14159265358979f;

    using vec3 = std::array<float, 3>;
    using text3 = std::array<std::string, 3>;

    struct param    { std::string m_Name; float m_Value = 0, m_Min = 0, m_Max = 0; std::string m_Help; float m_Step = 0; };     // Step: 0 = any value, 1 = whole numbers from Min, 2 = every second one ...
    struct value    { std::string m_Name, m_Formula; };
    struct material { std::string m_Name; std::string m_Path; float m_Size = 1; std::int32_t m_Grain = 0; };     // m_Grain (version 5): 1 when its texture has a grain (wood): it then runs along each part     // m_Size: how many metres one repeat of its texture covers (version 3)
    // A parameter's value on its steps: Min, Min + Step, Min + 2 Step ... (any value when Step is 0)
    inline float Snap( const param& P, float v ) noexcept { return P.m_Step > 0 ? P.m_Min + std::round( ( v - P.m_Min ) / P.m_Step ) * P.m_Step : v; }

    struct finish   { std::string m_Material; float m_R = 1, m_G = 1, m_B = 1, m_Rough = 0.6f, m_Metal = 0, m_Glow = 0, m_Opacity = 1; };     // (version 4) m_Glow: above 0 the material is lit by itself, in its colour; m_Opacity: below 1 one sees through it     // how a material looks: its colour (as picked on a screen, 0 to 1), how rough, how much metal
    struct profile_point { std::string m_Name, m_R, m_Y; };
    struct path_point    { std::string m_Name; text3 m_Point; };
    struct part
    {
        std::string     m_Name, m_Shape;
        text3           m_Size, m_Pos, m_Rot;
        std::string     m_Mirror, m_On, m_Material;
        int             m_iUse = -1;        // >= 0: the part came out of a used file, source::m_Used[m_iUse] (set by ExpandUses)
    };
    struct arg    { std::string m_Part, m_Name, m_Value; };
    struct repeat { std::string m_Part, m_Count; text3 m_Step; std::string m_Turn; };
    struct group  { std::string m_Name, m_Parts; text3 m_Pos; std::string m_Count; text3 m_Step; std::string m_Turn; };
    // Parts that hang on a hinge: written as they are with the hinge at 0 degrees, then turned together by Angle round the Axis through At.
    // Min and Max are how far it may turn (for a game that opens it while playing)
    struct hinge  { std::string m_Name, m_Parts; text3 m_At; std::string m_Axis, m_Angle, m_Min, m_Max; };
    // A light the model carries (a lantern's flame): where it is, on which part it sits (it turns with that part's hinge: light_at::m_At is where it stands then), and how
    // it shines. The mesh holds no light: whoever places the model in a level makes the lamps from this list.
    struct light  { std::string m_Name, m_On; text3 m_At; text3 m_Color = { "1", "1", "1" }; std::string m_Intensity = "4", m_Radius = "5";
                    int m_iUse = -1; std::string m_If; };      // set by ExpandUses for a lamp out of a used file: source::m_Used[m_iUse], and the use's own Arg if
    // A part of shape "use" after ExpandUses: which file, where its floor's middle goes and how far it is turned round Y.
    // m_iOuter: the use this one sits inside (a used file that uses a file), -1 for one written in the file itself
    struct used   { std::string m_Part, m_File; int m_iOuter = -1; text3 m_Pos; std::string m_Turn; };
    // An input of a used file that the using file sets: it must stay inside what the used file allows
    struct limit  { std::string m_Value, m_What; float m_Min = 0, m_Max = 0; };
    struct source
    {
        std::string                 m_Name;
        std::int32_t                m_Version   = 1;
        text3                       m_Size      = { "0", "0", "0" };
        std::int32_t                m_Triangles = 0;
        std::vector<param>          m_Params;
        std::vector<value>          m_Values;
        std::vector<material>       m_Materials;
        std::vector<finish>         m_Finishes;
        std::vector<profile_point>  m_Profiles;
        std::vector<path_point>     m_Paths;
        std::vector<part>           m_Parts;
        std::vector<arg>            m_Args;
        std::vector<repeat>         m_Repeats;
        std::vector<hinge>          m_Hinges;
        std::vector<light>          m_Lights;
        std::vector<group>          m_Groups;
        // Filled by ExpandUses (Load calls it): the parts of shape "use" are gone from m_Parts, the parts of the files they name stand
        // in their place as "<the part's name>/<their name>", and the inputs of those files are values "<the part's name>__<input>"
        std::vector<used>           m_Used;
        std::vector<limit>          m_Limits;
        std::vector<std::string>    m_Files;        // every file that was read for a "use", for whoever must know what the model depends on
    };

    struct box
    {
        vec3 m_Min = {}, m_Max = {};
        void Add( const vec3& P ) { for( int a = 0; a < 3; ++a ) { m_Min[a] = std::min( m_Min[a], P[a] ); m_Max[a] = std::max( m_Max[a], P[a] ); } }
        bool Touches( const box& B ) const { for( int a = 0; a < 3; ++a ) if( m_Min[a] > B.m_Max[a] + touch_tolerance_v || B.m_Min[a] > m_Max[a] + touch_tolerance_v ) return false; return true; }
        bool Inside( const box& B )  const { for( int a = 0; a < 3; ++a ) if( m_Min[a] < B.m_Min[a] - touch_tolerance_v || m_Max[a] > B.m_Max[a] + touch_tolerance_v ) return false; return true; }
    };
    // A box that may be turned: its middle, the three directions of its sides (each of length 1) and half of each side
    struct obox
    {
        vec3 m_C = {}; std::array<vec3, 3> m_Axis = { vec3{ 1, 0, 0 }, vec3{ 0, 1, 0 }, vec3{ 0, 0, 1 } }; vec3 m_Half = {};
        static float D( const vec3& A, const vec3& B ) { return A[0] * B[0] + A[1] * B[1] + A[2] * B[2]; }
        bool Holds( const vec3& P, float Tol ) const { const vec3 d{ P[0] - m_C[0], P[1] - m_C[1], P[2] - m_C[2] }; for( int a = 0; a < 3; ++a ) if( std::abs( D( d, m_Axis[a] ) ) > m_Half[a] + Tol ) return false; return true; }
        // Two boxes touch unless a direction keeps them apart: the three sides of each and the nine crosses of a side of each
        bool Touches( const obox& B, float Tol ) const
        {
            const vec3 t{ B.m_C[0] - m_C[0], B.m_C[1] - m_C[1], B.m_C[2] - m_C[2] };
            auto Apart = [&]( const vec3& L )
            {
                const float l2 = D( L, L ); if( l2 < 1e-10f ) return false;
                float ra = 0, rb = 0; for( int a = 0; a < 3; ++a ) { ra += m_Half[a] * std::abs( D( m_Axis[a], L ) ); rb += B.m_Half[a] * std::abs( D( B.m_Axis[a], L ) ); }
                return std::abs( D( t, L ) ) > ra + rb + Tol * std::sqrt( l2 );
            };
            for( int a = 0; a < 3; ++a ) if( Apart( m_Axis[a] ) || Apart( B.m_Axis[a] ) ) return false;
            for( int a = 0; a < 3; ++a ) for( int b = 0; b < 3; ++b )
            {
                const vec3& X = m_Axis[a]; const vec3& Y = B.m_Axis[b];
                if( Apart( { X[1] * Y[2] - X[2] * Y[1], X[2] * Y[0] - X[0] * Y[2], X[0] * Y[1] - X[1] * Y[0] } ) ) return false;
            }
            return true;
        }
    };
    struct corner { vec3 m_Pos, m_Normal; bool m_isWrapped = false; float m_U = 0, m_V = 0; };     // m_isWrapped: on a round side; m_U, m_V are metres round it and along it, for the texture

    // One solid of the finished model: a part, or one of its copies
    struct solid
    {
        std::string                 m_Name;
        std::int32_t                m_iPart     = 0;
        std::int32_t                m_iMaterial = 0;
        bool                        m_isPlainBox = false;       // a box that is not turned
        bool                        m_bSeeThrough = false;      // its material's Finish has Opacity below 1: it hides nothing
        bool                        m_isBox      = false;       // a box, turned or not: other parts can be hidden inside it
        std::int32_t                m_iHinge     = -1;          // the hinge of model::m_Hinges it hangs on, or -1
        std::int32_t                m_Round      = 0;           // for collision: 0 its box, 1 a cylinder standing on its own Y, 2 a sphere, 3 a tube (a capsule a stretch)
        std::int32_t                m_Collide    = -1;          // the Arg collide: -1 not said, 0 never a collision shape, 1 always one
        std::int32_t                m_Grain      = -1;          // the Arg grain: -1 not said (the material's Grain), 0 as the texture lies, 1 along the part, 2 across it
        float                       m_Volume     = 0;           // m3, of the shape it was made as
        std::vector<corner>         m_Corners;
        std::vector<std::array<std::int32_t, 3>> m_Triangles;
        std::vector<std::int32_t>   m_TriMaterial;              // empty: every triangle wears m_iMaterial. After a cut: the material of each triangle (the cut faces wear the cutter's)
        box                         m_Box;                      // all of it
        std::vector<box>            m_Pieces;                   // a tube has one a stretch, everything else one (not turned with the part: see m_Boxes)
        std::vector<obox>           m_Boxes;                    // what it touches with: the box round the part, turned with it; a tube has one a stretch
        vec3                        m_EndA = {}, m_EndB = {};   // the middle of its underside and of its top as it was made (a tube: its first and last point), where they are now
    };
    struct hinge_at { std::string m_Name; vec3 m_At = {}; int m_Axis = 1; float m_Angle = 0, m_Min = 0, m_Max = 0; };     // a hinge worked out: where, round which axis (0 X, 1 Y, 2 Z), how far it is turned and may turn
    struct light_at { std::string m_Name, m_On; vec3 m_At = {}; vec3 m_Color = { 1, 1, 1 }; float m_Intensity = 4, m_Radius = 5; int m_iHinge = -1; };   // a light worked out; m_iHinge: the hinge it turns with, or -1
    struct model
    {
        std::vector<hinge_at>       m_Hinges;
        std::vector<light_at>       m_Lights;
        // The checker's messages come in three weights. One list a weight; a message keeps its words whichever view shows it.
        std::vector<std::string>    m_Errors;       // stops the model: empty = the file is good, and only then is a model made
        std::vector<std::string>    m_Warnings;     // probably a mistake, and the model is made all the same (a parameter nothing uses)
        std::vector<std::string>    m_Remarks;      // may be meant (a part hidden inside another)
        std::vector<solid>          m_Solids;
        std::vector<solid>          m_Cutters;      // the parts that take away (Arg cuts), as they stand: not drawn, not bumped into, for an editor to show
        box                         m_Box;
        std::size_t                 m_nTriangles = 0;
    };

    //----------------------------------------------------------------------------------------------
    // The formula evaluator: + - * / unary minus, brackets, min(a,b), max(a,b), numbers, names
    //----------------------------------------------------------------------------------------------
    namespace details
    {
        inline bool Reserved( const std::string& N )
        {
            for( auto p : { "min", "max", "over", "mod", "rand", "abs", "floor", "round", "sin", "cos", "tan", "sqrt", "atan2", "i", "k" } ) if( N == p ) return true;
            return N.empty();
        }
        struct eval
        {
            const std::map<std::string, float>& m_Values;
            const char*                         m_p;
            std::string                         m_Error;

            void  Skip() { while( *m_p == ' ' || *m_p == '\t' ) ++m_p; }
            bool  Take( char c ) { Skip(); if( *m_p == c ) { ++m_p; return true; } return false; }

            float Primary()
            {
                Skip();
                if( Take('(') ) { float v = Sum(); if( !Take(')') && m_Error.empty() ) m_Error = "a bracket is not closed"; return v; }
                if( Take('-') ) return -Primary();
                if( Take('+') ) return Primary();
                if( (*m_p >= '0' && *m_p <= '9') || *m_p == '.' )
                {
                    char* pEnd = nullptr; const float v = std::strtof( m_p, &pEnd ); m_p = pEnd; return v;
                }
                if( std::isalpha( static_cast<unsigned char>(*m_p) ) || *m_p == '_' )
                {
                    std::string Name;
                    while( std::isalnum( static_cast<unsigned char>(*m_p) ) || *m_p == '_' ) Name += *m_p++;
                    if( Name == "min" || Name == "max" || Name == "over" || Name == "mod" )
                    {
                        if( !Take('(') ) { if( m_Error.empty() ) m_Error = Name + " needs two values in brackets"; return 0; }
                        const float a = Sum();
                        if( !Take(',') ) { if( m_Error.empty() ) m_Error = Name + " needs two values separated by a comma"; return 0; }
                        const float b = Sum();
                        if( !Take(')') && m_Error.empty() ) m_Error = "a bracket is not closed";
                        if( Name == "over" ) return a > b + 1e-6f ? 1.0f : 0.0f;       // "longer than": 1 when the first is more than the second, else 0
                        if( Name == "mod" ) { if( std::abs( b ) < 1e-9f ) { if( m_Error.empty() ) m_Error = "mod by zero"; return 0; } return a - b * std::floor( a / b + 1e-5f ); }     // what is left of a after whole b's: mod(i, 2) is 0 1 0 1
                        return Name == "min" ? std::min( a, b ) : std::max( a, b );
                    }
                    if( Name == "floor" || Name == "round" || Name == "abs" || Name == "rand" )
                    {
                        if( !Take('(') ) { if( m_Error.empty() ) m_Error = Name + " needs a value in brackets"; return 0; }
                        const float a = Sum();
                        if( !Take(')') && m_Error.empty() ) m_Error = "a bracket is not closed";
                        if( Name == "abs" ) return std::abs( a );
                        if( Name == "rand" )        // a number from 0 to 1 that looks like chance and is the same every time for the same value: rand(i), rand(i + 100)
                        {
                            std::uint32_t h = std::uint32_t( std::int64_t( std::llround( double( a ) * 1000.0 ) ) ) * 2654435761u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
                            return float( h & 0xFFFFFF ) / float( 0xFFFFFF );
                        }
                        return Name == "floor" ? std::floor( a + 1e-5f ) : std::round( a );
                    }
                    if( Name == "sin" || Name == "cos" || Name == "tan" || Name == "sqrt" )
                    {
                        if( !Take('(') ) { if( m_Error.empty() ) m_Error = Name + " needs a value in brackets"; return 0; }
                        const float a = Sum();
                        if( !Take(')') && m_Error.empty() ) m_Error = "a bracket is not closed";
                        const float r = a * 3.14159265358979f / 180.0f;
                        if( Name == "sqrt" ) { if( a < 0 ) { if( m_Error.empty() ) m_Error = "the square root of a number below zero"; return 0; } return std::sqrt( a ); }
                        return Name == "sin" ? std::sin( r ) : Name == "cos" ? std::cos( r ) : std::tan( r );
                    }
                    if( Name == "atan2" )
                    {
                        if( !Take('(') ) { if( m_Error.empty() ) m_Error = "atan2 needs two values in brackets"; return 0; }
                        const float a = Sum();
                        if( !Take(',') ) { if( m_Error.empty() ) m_Error = "atan2 needs two values separated by a comma"; return 0; }
                        const float b = Sum();
                        if( !Take(')') && m_Error.empty() ) m_Error = "a bracket is not closed";
                        return std::atan2( a, b ) * 180.0f / 3.14159265358979f;
                    }
                    if( auto It = m_Values.find( Name ); It != m_Values.end() ) return It->second;
                    if( Name == "i" ) { if( m_Error.empty() ) m_Error = "'i' (the number of the copy) can be used in a part's Pos and Rot only"; return 0; }
                    if( Name == "k" ) { if( m_Error.empty() ) m_Error = "'k' (the number of the group's copy) can be used in a part that is in a group only: in its Size, Pos, Rot and Arg lines"; return 0; }
                    if( m_Error.empty() ) m_Error = "'" + Name + "' is not a parameter";
                    return 0;
                }
                if( m_Error.empty() ) m_Error = *m_p ? std::format( "'{}' is not expected here", *m_p ) : std::string( "the formula ends too early" );
                return 0;
            }
            float Product()
            {
                float v = Primary();
                for(;;)
                {
                    if( Take('*') ) v *= Primary();
                    else if( Take('/') ) { const float d = Primary(); if( d == 0 && m_Error.empty() ) m_Error = "a division by zero"; v = d == 0 ? 0 : v / d; }
                    else return v;
                }
            }
            float Sum()
            {
                float v = Product();
                for(;;)
                {
                    if( Take('+') ) v += Product();
                    else if( Take('-') ) v -= Product();
                    else return v;
                }
            }
        };

        inline std::vector<std::string> Words( const std::string& S )
        {
            std::vector<std::string> L; std::string W;
            for( char c : S ) { if( c == ' ' || c == ',' || c == '\t' ) { if( !W.empty() ) L.push_back( W ); W.clear(); } else W += c; }
            if( !W.empty() ) L.push_back( W );
            if( L.size() == 1 && L[0] == "-" ) L.clear();
            return L;
        }

        inline vec3  Sub( const vec3& A, const vec3& B ) { return { A[0] - B[0], A[1] - B[1], A[2] - B[2] }; }
        inline vec3  Add( const vec3& A, const vec3& B ) { return { A[0] + B[0], A[1] + B[1], A[2] + B[2] }; }
        inline vec3  Mul( const vec3& A, float s )       { return { A[0] * s, A[1] * s, A[2] * s }; }
        inline float Dot( const vec3& A, const vec3& B ) { return A[0] * B[0] + A[1] * B[1] + A[2] * B[2]; }
        inline vec3  Cross( const vec3& A, const vec3& B ) { return { A[1] * B[2] - A[2] * B[1], A[2] * B[0] - A[0] * B[2], A[0] * B[1] - A[1] * B[0] }; }
        inline float Len( const vec3& A ) { return std::sqrt( Dot( A, A ) ); }
        inline vec3  Norm( const vec3& A ) { const float l = Len( A ); return l > 1e-12f ? Mul( A, 1.0f / l ) : vec3{ 0, 1, 0 }; }

        // Turn round X, then Y, then Z (degrees)
        inline vec3 Turn( vec3 P, const vec3& Deg )
        {
            for( int a = 0; a < 3; ++a )
            {
                if( Deg[a] == 0 ) continue;
                const float t = Deg[a] * pi_v / 180.0f, c = std::cos(t), s = std::sin(t);
                const int b = (a + 1) % 3, d = (a + 2) % 3;
                const float pb = P[b] * c - P[d] * s, pd = P[b] * s + P[d] * c;
                P[b] = pb; P[d] = pd;
            }
            return P;
        }

        // A shape being made, round its own centre
        struct mesh
        {
            std::vector<corner>                         m_Corners;
            std::vector<std::array<std::int32_t, 3>>    m_Triangles;
            std::vector<std::array<vec3, 2>>            m_Stretches;        // a tube's stretches (two ends each), for touching

            std::int32_t Corner( const vec3& P, const vec3& N ) { m_Corners.push_back( { P, N } ); return std::int32_t( m_Corners.size() - 1 ); }
            std::int32_t Wrapped( const vec3& P, const vec3& N, float U, float V ) { m_Corners.push_back( { P, N, true, U, V } ); return std::int32_t( m_Corners.size() - 1 ); }
            // Counter-clockwise seen from outside. A triangle without area (a point of a cone, the axis of a turned shape) is left out.
            void Triangle( std::int32_t a, std::int32_t b, std::int32_t c )
            {
                const auto N = Cross( Sub( m_Corners[b].m_Pos, m_Corners[a].m_Pos ), Sub( m_Corners[c].m_Pos, m_Corners[a].m_Pos ) );
                if( Dot( N, N ) < 1e-16f ) return;
                m_Triangles.push_back( { a, b, c } );
            }
            void Quad( std::int32_t a, std::int32_t b, std::int32_t c, std::int32_t d ) { Triangle( a, b, c ); Triangle( a, c, d ); }
        };

        inline void Box( mesh& M, const vec3& Size )
        {
            static constexpr int corner_v[4][2] = { {-1,-1}, {1,-1}, {1,1}, {-1,1} };
            for( int a = 0; a < 3; ++a ) for( int s = -1; s <= 1; s += 2 )
            {
                const int b = (a + 1) % 3, c = (a + 2) % 3;
                vec3 N = {}; N[a] = float(s);
                std::int32_t iv[4];
                for( int k = 0; k < 4; ++k )
                {
                    vec3 P; P[a] = s * Size[a] * 0.5f; P[b] = corner_v[k][0] * Size[b] * 0.5f; P[c] = corner_v[k][1] * Size[c] * 0.5f;
                    iv[k] = M.Corner( P, N );
                }
                if( s > 0 ) M.Quad( iv[0], iv[1], iv[2], iv[3] ); else M.Quad( iv[3], iv[2], iv[1], iv[0] );
            }
        }

        // A box with its twelve edges cut at 45 degrees, Bevel metres wide on each face (a chamfer). Every face keeps its own flat
        // normal on all its corners, and an edge's strip runs between the corners of the two faces it joins: so the light turns
        // smoothly across the strip and the faces stay flat. 24 corners as a plain box has, 44 triangles for its 12.
        inline void BevelBox( mesh& M, const vec3& Size, float Bevel )
        {
            const vec3 H = { Size[0] * 0.5f, Size[1] * 0.5f, Size[2] * 0.5f };
            // The corner of the box with signs (sx, sy, sz), as the face along axis a sees it: pulled in along the other two
            std::int32_t V[8][3];
            for( int c = 0; c < 8; ++c ) for( int a = 0; a < 3; ++a )
            {
                vec3 P, N = {};
                for( int k = 0; k < 3; ++k ) { const float s = ( c >> k ) & 1 ? 1.0f : -1.0f; P[k] = s * ( k == a ? H[k] : H[k] - Bevel ); if( k == a ) N[k] = s; }
                V[c][a] = M.Corner( P, N );
            }
            // Counter-clockwise seen from outside: the shape is round its own middle, so outside is away from it
            auto Out = [&]( std::int32_t a, std::int32_t b, std::int32_t c )
            {
                const auto& A = M.m_Corners[a].m_Pos; const auto& B = M.m_Corners[b].m_Pos; const auto& C = M.m_Corners[c].m_Pos;
                const vec3 Mid = { ( A[0] + B[0] + C[0] ) / 3, ( A[1] + B[1] + C[1] ) / 3, ( A[2] + B[2] + C[2] ) / 3 };
                if( Dot( Cross( Sub( B, A ), Sub( C, A ) ), Mid ) >= 0 ) M.Triangle( a, b, c ); else M.Triangle( a, c, b );
            };
            for( int a = 0; a < 3; ++a )
            {
                const int b = ( a + 1 ) % 3, c = ( a + 2 ) % 3;
                for( int s = 0; s < 2; ++s )
                {   // the face along a on side s: its four corners, in order round it
                    const int c0 = ( s << a ), c1 = c0 | ( 1 << b ), c2 = c1 | ( 1 << c ), c3 = c0 | ( 1 << c );
                    Out( V[c0][a], V[c1][a], V[c2][a] ); Out( V[c0][a], V[c2][a], V[c3][a] );
                }
                for( int sb = 0; sb < 2; ++sb ) for( int sc = 0; sc < 2; ++sc )
                {   // the edge that runs along a, between the face along b and the face along c
                    const int lo = ( sb << b ) | ( sc << c ), hi = lo | ( 1 << a );
                    Out( V[lo][b], V[hi][b], V[hi][c] ); Out( V[lo][b], V[hi][c], V[lo][c] );
                }
            }
            for( int c = 0; c < 8; ++c ) Out( V[c][0], V[c][1], V[c][2] );      // the eight corners
        }

        // A box with its edges and corners rounded: a quarter circle of radius Bevel in Round flat strips (2, 4, 6 or 8) where
        // BevelBox has one. Each face is a grid whose outer rows bend round the edge: a point of the plain box's surface is pulled
        // to the inner box (the box smaller by Bevel on every side) and pushed out again by Bevel, which puts it on the face, on an
        // edge's quarter cylinder or on a corner's eighth of a sphere, with the normal that belongs there. The rows are spaced so
        // the strips are of even angle. 12 x (Round + 1) squared triangles: 108 for Round 2, 300 for 4, 972 for 8.
        inline void RoundBox( mesh& M, const vec3& Size, float Bevel, int Round )
        {
            const int   n = std::max( 1, Round / 2 );                       // strips on each face's side of an edge
            const vec3  H = { Size[0] * 0.5f, Size[1] * 0.5f, Size[2] * 0.5f };
            // where the rows of a face lie along one of its own axes (half length h): n + 1 on each side, from the edge inwards
            auto Rows = [&]( float h )
            {
                std::vector<float> R;
                for( int i = 0; i <= n; ++i ) R.push_back( -( h - Bevel ) - Bevel * std::tan( 0.785398163f * float( n - i ) / float( n ) ) );
                for( int i = n; i >= 0; --i ) R.push_back(  ( h - Bevel ) + Bevel * std::tan( 0.785398163f * float( n - i ) / float( n ) ) );
                return R;
            };
            for( int a = 0; a < 3; ++a ) for( int s = -1; s <= 1; s += 2 )
            {
                const int  b = ( a + 1 ) % 3, c = ( a + 2 ) % 3;
                const auto Rb = Rows( H[b] ), Rc = Rows( H[c] );
                const int  W = int( Rb.size() );
                std::vector<std::int32_t> I( Rb.size() * Rc.size() );
                for( int j = 0; j < int( Rc.size() ); ++j ) for( int i = 0; i < W; ++i )
                {
                    vec3 P; P[a] = float( s ) * H[a]; P[b] = Rb[i]; P[c] = Rc[j];
                    vec3 In, N;
                    for( int k = 0; k < 3; ++k ) In[k] = std::clamp( P[k], -( H[k] - Bevel ), H[k] - Bevel );
                    N = Norm( Sub( P, In ) );
                    I[j * W + i] = M.Corner( { In[0] + N[0] * Bevel, In[1] + N[1] * Bevel, In[2] + N[2] * Bevel }, N );
                }
                for( int j = 0; j + 1 < int( Rc.size() ); ++j ) for( int i = 0; i + 1 < W; ++i )
                {
                    const std::int32_t q0 = I[j * W + i], q1 = I[j * W + i + 1], q2 = I[( j + 1 ) * W + i + 1], q3 = I[( j + 1 ) * W + i];
                    if( s > 0 ) M.Quad( q0, q1, q2, q3 ); else M.Quad( q3, q2, q1, q0 );
                }
            }
        }

        // A box whose top is narrower along X than its bottom: Top is the top's width as a part of the bottom's (0 = a ridge).
        inline void Wedge( mesh& M, const vec3& Size, float Top )
        {
            const float hx = Size[0] * 0.5f, hy = Size[1] * 0.5f, hz = Size[2] * 0.5f, tx = hx * Top;
            const vec3 P[8] = { { -hx, -hy, -hz }, { hx, -hy, -hz }, { hx, -hy, hz }, { -hx, -hy, hz }, { -tx, hy, -hz }, { tx, hy, -hz }, { tx, hy, hz }, { -tx, hy, hz } };
            auto Face = [&]( int a, int b, int c, int d )
            {
                vec3 N = Cross( Sub( P[b], P[a] ), Sub( P[c], P[a] ) ); if( Dot( N, N ) < 1e-16f ) N = Cross( Sub( P[c], P[a] ), Sub( P[d], P[a] ) );
                N = Norm( N );
                M.Quad( M.Corner( P[a], N ), M.Corner( P[b], N ), M.Corner( P[c], N ), M.Corner( P[d], N ) );
            };
            Face( 0, 1, 2, 3 );     // bottom
            Face( 7, 6, 5, 4 );     // top
            Face( 3, 2, 6, 7 );     // front (+Z)
            Face( 1, 0, 4, 5 );     // back
            Face( 2, 1, 5, 6 );     // +X slope
            Face( 0, 3, 7, 4 );     // -X slope
        }

        // An outline (r, y) turned round Y. r is a factor of the two half sizes, so the shape may be oval.
        // The outline runs from the bottom to the top with the outside on its right; Sweep under 360 leaves it open at the two cuts.
        inline void Turned( mesh& M, const std::vector<std::array<float, 2>>& Outline, float rx, float rz, int Sides, float SweepDeg )
        {
            const bool Closed = SweepDeg >= 359.999f;
            const int  nCols  = Sides + 1;
            const float rBoth = 0.5f * ( rx + rz );
            float Along = 0;        // metres along the outline so far, for the texture
            for( std::size_t i = 0; i + 1 < Outline.size(); ++i )
            {
                const float r0 = Outline[i][0], y0 = Outline[i][1], r1 = Outline[i + 1][0], y1 = Outline[i + 1][1];
                if( std::abs( r0 - r1 ) < 1e-7f && std::abs( y0 - y1 ) < 1e-7f ) continue;
                // The outline's normal in its own plane: to the right of its direction
                const float rAvg = 0.5f * ( rx + rz );
                float nr = ( y1 - y0 ), ny = -( r1 - r0 ) * rAvg; { const float l = std::sqrt( nr * nr + ny * ny ); nr /= l; ny /= l; }
                const float Band = std::sqrt( ( r1 - r0 ) * ( r1 - r0 ) * rBoth * rBoth + ( y1 - y0 ) * ( y1 - y0 ) );
                std::vector<std::int32_t> Lo( nCols ), Hi( nCols );
                for( int k = 0; k < nCols; ++k )
                {
                    const float t = ( SweepDeg * pi_v / 180.0f ) * float( Closed ? k % Sides : k ) / float( Sides );
                    const float c = std::cos(t), s = std::sin(t);
                    const vec3 N = Norm( { nr * c / std::max( rx, 1e-6f ) * rAvg, ny, nr * s / std::max( rz, 1e-6f ) * rAvg } );
                    // A band that stands (a side) carries the texture round it: metres round at its own radius, measured from the
                    // middle of the turn, and metres along the outline. A band that lies (a top, a bottom) is textured flat, as a box's.
                    const vec3 PLo = { c * rx * r0, y0, s * rz * r0 }, PHi = { c * rx * r1, y1, s * rz * r1 };
                    if( std::abs( ny ) < 0.7f )
                    {
                        const float Turn = ( SweepDeg * pi_v / 180.0f ) * ( float( k ) / float( Sides ) - 0.5f );
                        Lo[k] = M.Wrapped( PLo, N, Turn * rBoth * r0, Along );
                        Hi[k] = M.Wrapped( PHi, N, Turn * rBoth * r1, Along + Band );
                    }
                    else { Lo[k] = M.Corner( PLo, N ); Hi[k] = M.Corner( PHi, N ); }
                }
                Along += Band;
                for( int k = 0; k < Sides; ++k ) M.Quad( Lo[k], Hi[k], Hi[k + 1], Lo[k + 1] );
            }
        }

        // A flat outline as triangles: ears cut off one after another. Out: three numbers of the outline's points a triangle,
        // counter-clockwise. -> false when the outline crosses itself or has no area.
        inline bool Ears( const std::vector<std::array<float, 2>>& P, std::vector<std::array<int, 3>>& Out )
        {
            const int n = int( P.size() ); if( n < 3 ) return false;
            float Area = 0; for( int i = 0; i < n; ++i ) { const auto& a = P[std::size_t( i )]; const auto& b = P[std::size_t( ( i + 1 ) % n )]; Area += a[0] * b[1] - b[0] * a[1]; }
            if( std::abs( Area ) < 1e-10f ) return false;
            std::vector<int> V( std::size_t( n ), 0 ); for( int i = 0; i < n; ++i ) V[std::size_t( i )] = Area > 0 ? i : n - 1 - i;
            auto Cr = [&]( int a, int b, int c ) { return ( P[std::size_t( b )][0] - P[std::size_t( a )][0] ) * ( P[std::size_t( c )][1] - P[std::size_t( a )][1] ) - ( P[std::size_t( b )][1] - P[std::size_t( a )][1] ) * ( P[std::size_t( c )][0] - P[std::size_t( a )][0] ); };
            int Guard = 0;
            while( V.size() > 3 )
            {
                bool Cut = false;
                for( std::size_t i = 0; i < V.size(); ++i )
                {
                    const int a = V[( i + V.size() - 1 ) % V.size()], b = V[i], c = V[( i + 1 ) % V.size()];
                    if( Cr( a, b, c ) <= 1e-12f ) continue;         // a corner that turns in, or a straight one
                    bool Holds = false;
                    for( int q : V ) if( q != a && q != b && q != c && Cr( a, b, q ) >= -1e-12f && Cr( b, c, q ) >= -1e-12f && Cr( c, a, q ) >= -1e-12f ) { Holds = true; break; }
                    if( Holds ) continue;
                    Out.push_back( { a, b, c } ); V.erase( V.begin() + std::ptrdiff_t( i ) ); Cut = true; break;
                }
                if( !Cut )      // only straight corners are left, or the outline crosses itself
                {
                    bool Straight = false;
                    for( std::size_t i = 0; i < V.size() && !Straight; ++i ) if( std::abs( Cr( V[( i + V.size() - 1 ) % V.size()], V[i], V[( i + 1 ) % V.size()] ) ) <= 1e-12f ) { V.erase( V.begin() + std::ptrdiff_t( i ) ); Straight = true; }
                    if( !Straight || ++Guard > 4 * n ) return false;
                }
            }
            if( V.size() == 3 && Cr( V[0], V[1], V[2] ) > 1e-12f ) Out.push_back( { V[0], V[1], V[2] } );
            return !Out.empty();
        }

        // A flat outline (x, y in metres, any way round) pushed out along Z to a plate of the given thickness, round the middle
        inline bool Plate( mesh& M, std::vector<std::array<float, 2>> P, float Thick )
        {
            // two sides that are no neighbours must not cross
            {
                const std::size_t n = P.size();
                auto Cr = []( const std::array<float, 2>& a, const std::array<float, 2>& b, const std::array<float, 2>& c ) { return ( b[0] - a[0] ) * ( c[1] - a[1] ) - ( b[1] - a[1] ) * ( c[0] - a[0] ); };
                for( std::size_t i = 0; i < n; ++i ) for( std::size_t j = i + 2; j < n; ++j )
                {
                    if( i == 0 && j + 1 == n ) continue;
                    const auto& a = P[i]; const auto& b = P[( i + 1 ) % n]; const auto& c = P[j]; const auto& d = P[( j + 1 ) % n];
                    if( Cr( a, b, c ) * Cr( a, b, d ) < 0 && Cr( c, d, a ) * Cr( c, d, b ) < 0 ) return false;
                }
            }
            std::vector<std::array<int, 3>> Tris; if( !Ears( P, Tris ) ) return false;
            float Area = 0; for( std::size_t i = 0; i < P.size(); ++i ) { const auto& a = P[i]; const auto& b = P[( i + 1 ) % P.size()]; Area += a[0] * b[1] - b[0] * a[1]; }
            const float hz = Thick * 0.5f;
            for( int Face = 0; Face < 2; ++Face )
            {
                const vec3 N = { 0, 0, Face ? -1.0f : 1.0f };
                std::vector<std::int32_t> C; for( auto& p : P ) C.push_back( M.Corner( { p[0], p[1], Face ? -hz : hz }, N ) );
                for( auto& T : Tris ) { if( Face ) M.Triangle( C[std::size_t( T[0] )], C[std::size_t( T[2] )], C[std::size_t( T[1] )] ); else M.Triangle( C[std::size_t( T[0] )], C[std::size_t( T[1] )], C[std::size_t( T[2] )] ); }
            }
            float Along = 0;
            for( std::size_t i = 0; i < P.size(); ++i )
            {
                auto a = P[i], b = P[( i + 1 ) % P.size()]; if( Area < 0 ) std::swap( a, b );     // now the inside is on the left of a -> b
                const float L = std::sqrt( ( b[0] - a[0] ) * ( b[0] - a[0] ) + ( b[1] - a[1] ) * ( b[1] - a[1] ) ); if( L < 1e-7f ) continue;
                const vec3 N = { ( b[1] - a[1] ) / L, -( b[0] - a[0] ) / L, 0 };
                const auto a0 = M.Wrapped( { a[0], a[1], hz }, N, Along, hz ), b0 = M.Wrapped( { b[0], b[1], hz }, N, Along + L, hz ), b1 = M.Wrapped( { b[0], b[1], -hz }, N, Along + L, -hz ), a1 = M.Wrapped( { a[0], a[1], -hz }, N, Along, -hz );
                M.Quad( a0, a1, b1, b0 );
                Along += L;
            }
            return true;
        }

        // The two flat ends of a turned shape that does not go all the way round: its outline at the start and at the end of the turn.
        // The outline must be closed in itself (start on the axis and end on it, or come back to its first point) and bulge nowhere inward.
        inline void TurnedEnds( mesh& M, std::vector<std::array<float, 2>> Outline, float rx, float rz, float SweepDeg )
        {
            if( Outline.size() > 1 && std::abs( Outline.front()[0] - Outline.back()[0] ) < 1e-7f && std::abs( Outline.front()[1] - Outline.back()[1] ) < 1e-7f ) Outline.pop_back();
            for( int e = 0; e < 2; ++e )
            {
                const float t = e ? SweepDeg * pi_v / 180.0f : 0.0f, c = std::cos( t ), s = std::sin( t );
                const vec3 N = Norm( e ? vec3{ -s * rz, 0, c * rx } : vec3{ s * rz, 0, -c * rx } );     // along the turn at the end, against it at the start
                std::vector<std::int32_t> C; for( auto& p : Outline ) C.push_back( M.Corner( { c * rx * p[0], p[1], s * rz * p[0] }, N ) );
                for( std::size_t k = 1; k + 1 < C.size(); ++k )
                {
                    const vec3 Tn = Cross( Sub( M.m_Corners[std::size_t( C[k] )].m_Pos, M.m_Corners[std::size_t( C[0] )].m_Pos ), Sub( M.m_Corners[std::size_t( C[k + 1] )].m_Pos, M.m_Corners[std::size_t( C[0] )].m_Pos ) );
                    if( Dot( Tn, N ) >= 0 ) M.Triangle( C[0], C[k], C[k + 1] ); else M.Triangle( C[0], C[k + 1], C[k] );
                }
            }
        }

        // A round tube along a list of points, with flat ends. Corners sharper than nothing are rounded when Bend > 0.
        inline void Tube( mesh& M, std::vector<vec3> Points, float Radius, float Bend, int Sides, float Taper = 1, float TurnDeg = 0 )
        {
            // Round the corners: each inner point becomes a short arc
            if( Bend > 0 && Points.size() > 2 )
            {
                std::vector<vec3> Out{ Points.front() };
                for( std::size_t i = 1; i + 1 < Points.size(); ++i )
                {
                    const vec3 A = Norm( Sub( Points[i - 1], Points[i] ) ), B = Norm( Sub( Points[i + 1], Points[i] ) );
                    const float Cos = std::clamp( Dot( A, B ), -1.0f, 1.0f ), Half = std::acos( Cos ) * 0.5f;        // half the angle between the two stretches
                    if( Half > pi_v * 0.5f - 0.01f || Half < 0.01f ) { Out.push_back( Points[i] ); continue; }       // straight on, or folded back
                    float Cut = Bend / std::tan( Half );
                    Cut = std::min( { Cut, Len( Sub( Points[i - 1], Points[i] ) ) * 0.49f, Len( Sub( Points[i + 1], Points[i] ) ) * 0.49f } );
                    const float R  = Cut * std::tan( Half );
                    const vec3  P0 = Add( Points[i], Mul( A, Cut ) ), P1 = Add( Points[i], Mul( B, Cut ) );
                    const vec3  C  = Add( Points[i], Mul( Norm( Add( A, B ) ), R / std::sin( Half ) ) );
                    constexpr int steps_v = 6;
                    for( int k = 0; k <= steps_v; ++k )
                    {
                        // From P0 to P1 round C: mix the two spokes and put the point back on the circle
                        const float t = float(k) / steps_v;
                        const vec3 Spoke = Norm( Add( Mul( Sub( P0, C ), 1 - t ), Mul( Sub( P1, C ), t ) ) );
                        Out.push_back( Add( C, Mul( Spoke, R ) ) );
                    }
                }
                Out.push_back( Points.back() );
                Points = std::move( Out );
            }

            // A ring at every point, carried along so it does not twist
            std::vector<std::vector<std::int32_t>> Rings;
            vec3 Side = {};
            float Along = 0;        // metres along the tube so far, for the texture
            // Taper: the thickness at the far end as a part of the thickness at the start, changing evenly along the way
            float Whole = 0; for( std::size_t i = 1; i < Points.size(); ++i ) Whole += Len( Sub( Points[i], Points[i - 1] ) );
            const float Turn0 = TurnDeg * pi_v / 180.0f;
            for( std::size_t i = 0; i < Points.size(); ++i )
            {
                vec3 Dir;
                if( i == 0 )                       Dir = Norm( Sub( Points[1], Points[0] ) );
                else if( i + 1 == Points.size() )  Dir = Norm( Sub( Points[i], Points[i - 1] ) );
                else                               Dir = Norm( Add( Norm( Sub( Points[i], Points[i - 1] ) ), Norm( Sub( Points[i + 1], Points[i] ) ) ) );
                if( i == 0 ) Side = std::abs( Dir[1] ) < 0.9f ? Norm( Cross( { 0, 1, 0 }, Dir ) ) : Norm( Cross( { 1, 0, 0 }, Dir ) );
                else         Side = Norm( Sub( Side, Mul( Dir, Dot( Side, Dir ) ) ) );
                if( i > 0 ) Along += std::sqrt( Dot( Sub( Points[i], Points[i - 1] ), Sub( Points[i], Points[i - 1] ) ) );
                const vec3 Up = Cross( Dir, Side );
                // At a corner the ring is stretched so the tube keeps its width on both stretches
                float Stretch = 1.0f;
                if( i > 0 && i + 1 < Points.size() ) Stretch = 1.0f / std::max( 0.3f, Dot( Dir, Norm( Sub( Points[i], Points[i - 1] ) ) ) );
                std::vector<std::int32_t> Ring( Sides + 1 );
                const float Here = Radius * ( 1 + ( Taper - 1 ) * ( Whole > 0 ? Along / Whole : 0 ) );
                for( int k = 0; k <= Sides; ++k )
                {
                    const float t = Turn0 + 2 * pi_v * float( k % Sides ) / float( Sides );
                    const vec3 N = Add( Mul( Side, std::cos(t) ), Mul( Up, std::sin(t) ) );
                    Ring[k] = M.Wrapped( Add( Points[i], Mul( N, Here * Stretch ) ), N, 2 * pi_v * Radius * ( float( k ) / float( Sides ) - 0.5f ), Along );
                }
                Rings.push_back( Ring );
                if( i > 0 ) M.m_Stretches.push_back( { Points[i - 1], Points[i] } );
            }
            for( std::size_t i = 0; i + 1 < Rings.size(); ++i ) for( int k = 0; k < Sides; ++k ) M.Quad( Rings[i][k], Rings[i][k + 1], Rings[i + 1][k + 1], Rings[i + 1][k] );
            // The two ends
            for( int e = 0; e < 2; ++e )
            {
                const auto& Ring = e ? Rings.back() : Rings.front();
                const vec3  P    = e ? Points.back() : Points.front();
                const vec3  N    = e ? Norm( Sub( Points.back(), Points[Points.size() - 2] ) ) : Norm( Sub( Points[0], Points[1] ) );
                const auto  iC   = M.Corner( P, N );
                std::vector<std::int32_t> Rim( Sides );
                for( int k = 0; k < Sides; ++k ) Rim[k] = M.Corner( M.m_Corners[Ring[k]].m_Pos, N );
                for( int k = 0; k < Sides; ++k ) { if( e ) M.Triangle( iC, Rim[k], Rim[(k + 1) % Sides] ); else M.Triangle( iC, Rim[(k + 1) % Sides], Rim[k] ); }
            }
        }
    }

    namespace details
    {
        // A bare tree: a trunk and up to four levels of branches, each a bent tube that thins to its tip. Everything about one
        // individual comes from the seed, so the same file with another seed is another tree of the same kind.
        struct tree_desc
        {
            int                 m_Seed      = 1;
            int                 m_Levels    = 2;                    // levels of branches on the trunk
            int                 m_Sides     = 8;                    // round the trunk; two fewer each level, never under 3
            float               m_Radius    = 0.035f;               // the trunk at the floor, as a part of the height
            float               m_First     = 0.35f;                // where the first branch leaves the trunk, as a part of the height
            float               m_Tip       = 0.15f;                // a tip's thickness as a part of its own start
            std::vector<float>  m_Branches  = { 5, 3, 3, 3 };       // children at each level
            std::vector<float>  m_Angle     = { 55, 45, 40, 40 };   // degrees away from the parent
            std::vector<float>  m_Length    = { 0.5f, 0.55f, 0.5f, 0.5f };   // a child's length as a part of its parent's
            std::vector<float>  m_Bend      = { 0, 0, 0, 0 };       // the curve: sideways at even places from root to tip, as a part of the length
            int                 m_LeafCount = 0;                    // leaf cards on each limb of the last level (0: a bare tree)
            float               m_LeafSize  = 0.5f;                 // a card's side in metres: one whole picture of the leaf material
        };

        // -> empty, or what is wrong with the result (a branch under the floor). Fills M with the tree inside the box Size,
        // its foot on the middle of the box's bottom. Branches says how many tubes were made.
        inline std::string Tree( mesh& M, mesh& Leaves, const vec3& Size, const tree_desc& D, int& Branches )
        {
            struct limb { std::vector<vec3> m_Pts; float m_R0, m_R1; int m_Level; };
            std::uint32_t Count = 0;
            auto Rnd = [&]() -> float
            {
                std::uint32_t h = ( std::uint32_t( D.m_Seed ) * 9781u + ++Count ) * 2654435761u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
                return float( h & 0xFFFFFF ) / float( 0xFFFFFF );
            };
            // the curve at t (0 the root, 1 the tip), less its value at the root so a limb starts where it is put
            auto Curve = [&]( float t ) -> float
            {
                const float x = std::clamp( t, 0.0f, 1.0f ) * float( D.m_Bend.size() - 1 ); const std::size_t i = std::min( std::size_t( x ), D.m_Bend.size() - 2 );
                return D.m_Bend[i] + ( D.m_Bend[i + 1] - D.m_Bend[i] ) * ( x - float( i ) ) - D.m_Bend[0];
            };
            auto At = [&]( const limb& L, float t, vec3& Pos, vec3& Dir )
            {
                const float x = std::clamp( t, 0.0f, 1.0f ) * float( L.m_Pts.size() - 1 ); const std::size_t i = std::min( std::size_t( x ), L.m_Pts.size() - 2 );
                Pos = Add( L.m_Pts[i], Mul( Sub( L.m_Pts[i + 1], L.m_Pts[i] ), x - float( i ) ) ); Dir = Norm( Sub( L.m_Pts[i + 1], L.m_Pts[i] ) );
            };
            auto Length = [&]( const limb& L ) { float s = 0; for( std::size_t i = 1; i < L.m_Pts.size(); ++i ) s += Len( Sub( L.m_Pts[i], L.m_Pts[i - 1] ) ); return s; };

            // (with leaves the wood is made for a box one card smaller on every side, so the cards stay inside the promise too)
            const float Card = D.m_LeafCount > 0 ? D.m_LeafSize : 0.0f;
            if( Card * 3 > std::min( { Size[0], Size[1], Size[2] } ) ) return std::format( "its leaf cards are {} m (the leaf material's Size) and its box is only {} m at its smallest: a card is at most a third of that", Card, std::min( { Size[0], Size[1], Size[2] } ) );
            const float H = Size[1] - Card;
            std::vector<limb> Limbs;
            {   // the trunk: straight up, bent sideways by the curve towards a side the seed picks
                limb T; T.m_Level = 0; T.m_R0 = D.m_Radius * H; T.m_R1 = T.m_R0 * D.m_Tip;
                const float a = Rnd() * 2 * pi_v; const vec3 Lean = { std::cos( a ), 0, std::sin( a ) };
                const int n = std::max( 4, int( D.m_Bend.size() ) - 1 );
                for( int j = 0; j <= n; ++j )
                {
                    const float t = float( j ) / float( n ); T.m_Pts.push_back( Add( vec3{ 0, t * H, 0 }, Mul( Lean, Curve( t ) * H ) ) );
                    if( j == 0 ) T.m_Pts.push_back( { 0, 0.01f * H, 0 } );     // a first step straight up, so a bent trunk still stands flat on the floor
                }
                Limbs.push_back( std::move( T ) );
            }
            for( std::size_t iParent = 0; iParent < Limbs.size(); ++iParent )
            {
                const int Level = Limbs[iParent].m_Level; if( Level >= D.m_Levels ) continue;
                const int   n     = int( D.m_Branches[std::size_t( Level )] );
                const float From  = Level == 0 ? D.m_First : 0.3f, ParentLen = Length( Limbs[iParent] );
                const float Turn0 = Rnd() * 2 * pi_v;
                for( int c = 0; c < n; ++c )
                {
                    const limb& Pa = Limbs[iParent];
                    const float u = ( float( c ) + 0.5f + ( Rnd() - 0.5f ) * 0.6f ) / float( n ), t = From + ( 0.95f - From ) * u;
                    vec3 Pos, Dir; At( Pa, t, Pos, Dir );
                    // away from the parent by the level's angle, round it by the golden angle so neighbours do not line up
                    const vec3  Side  = std::abs( Dir[1] ) < 0.9f ? Norm( Cross( { 0, 1, 0 }, Dir ) ) : Norm( Cross( { 1, 0, 0 }, Dir ) ), Up = Cross( Dir, Side );
                    const float Round = Turn0 + float( c ) * 2.39996f + ( Rnd() - 0.5f ) * 0.5f;
                    const float Away  = D.m_Angle[std::size_t( Level )] * ( 0.85f + 0.3f * Rnd() ) * pi_v / 180.0f;
                    const vec3  Out   = Add( Mul( Side, std::cos( Round ) ), Mul( Up, std::sin( Round ) ) );
                    const vec3  Go    = Norm( Add( Mul( Dir, std::cos( Away ) ), Mul( Out, std::sin( Away ) ) ) );
                    // shorter towards the parent's tip, which gives the crown its shape
                    const float L     = ParentLen * D.m_Length[std::size_t( Level )] * ( 1.0f - 0.55f * u ) * ( 0.8f + 0.4f * Rnd() );
                    // the curve lifts a branch: sideways means towards the sky, as far as that is across the branch
                    vec3 Lift = Sub( vec3{ 0, 1, 0 }, Mul( Go, Go[1] ) ); Lift = Len( Lift ) > 1e-3f ? Norm( Lift ) : Out;
                    limb Ch; Ch.m_Level = Level + 1;
                    const float ParentR = Pa.m_R0 + ( Pa.m_R1 - Pa.m_R0 ) * t;
                    Ch.m_R0 = ParentR * 0.62f; Ch.m_R1 = Ch.m_R0 * D.m_Tip;
                    const int Segs = Level == 0 ? 3 : 2;
                    for( int j = 0; j <= Segs; ++j ) { const float s = float( j ) / float( Segs ); Ch.m_Pts.push_back( Add( Add( Pos, Mul( Go, L * s ) ), Mul( Lift, Curve( s ) * L ) ) ); }
                    Limbs.push_back( std::move( Ch ) );
                }
            }

            // The whole tree is made to fit the box it was promised: as tall as Size says, or smaller when it would be too wide
            float Top = 1e-6f, Wide[2] = { 1e-6f, 1e-6f }, Low = 0;
            for( auto& L : Limbs ) for( auto& P : L.m_Pts )
            {
                Top = std::max( Top, P[1] + L.m_R1 ); Low = std::min( Low, P[1] );
                Wide[0] = std::max( Wide[0], std::abs( P[0] ) + L.m_R0 ); Wide[1] = std::max( Wide[1], std::abs( P[2] ) + L.m_R0 );
            }
            const float Fit = std::min( { H / Top, ( Size[0] * 0.5f - Card ) / Wide[0], ( Size[2] * 0.5f - Card ) / Wide[1] } );
            if( Low < -0.02f * H ) return std::format( "a branch of it ends {:.2f} m under its own foot; lower Arg angle, or raise the second number of Arg trunk so the first branch leaves higher", -Low * Fit );
            const vec3  Foot = { 0, -Size[1] * 0.5f, 0 };
            for( auto& L : Limbs )
            {
                for( auto& P : L.m_Pts ) P = Add( Foot, Mul( P, Fit ) );
                const int Sides = std::max( 3, D.m_Sides - 2 * L.m_Level );
                Tube( M, L.m_Pts, L.m_R0 * Fit, 0, Sides, L.m_R1 / L.m_R0 );
                if( D.m_LeafCount <= 0 || L.m_Level != D.m_Levels ) continue;
                // Leaf cards on a limb of the last level: a square that starts at the limb and reaches away from it, with two
                // faces (a material shows one side only), each face the whole picture once (U and V are metres, 0 to the card's side)
                for( int c = 0; c < D.m_LeafCount; ++c )
                {
                    vec3 Pos, Dir; At( L, 0.25f + 0.75f * ( float( c ) + Rnd() ) / float( D.m_LeafCount ), Pos, Dir );
                    const vec3  Side = std::abs( Dir[1] ) < 0.9f ? Norm( Cross( { 0, 1, 0 }, Dir ) ) : Norm( Cross( { 1, 0, 0 }, Dir ) ), Up = Cross( Dir, Side );
                    const float a    = Rnd() * 2 * pi_v;
                    const vec3  Out  = Add( Mul( Side, std::cos( a ) ), Mul( Up, std::sin( a ) ) ), N = Norm( Cross( Dir, Out ) );
                    const vec3  X    = Mul( Dir, Card * 0.5f ), Y = Mul( Out, Card );
                    const vec3  Q[4] = { Sub( Pos, X ), Add( Pos, X ), Add( Add( Pos, X ), Y ), Add( Sub( Pos, X ), Y ) };
                    const float U[4] = { 0, Card, Card, 0 }, V[4] = { 0, 0, Card, Card };
                    std::int32_t F[4], B[4];
                    for( int k = 0; k < 4; ++k ) { F[k] = Leaves.Wrapped( Q[k], N, U[k], V[k] ); B[k] = Leaves.Wrapped( Q[k], Mul( N, -1.0f ), U[k], V[k] ); }
                    Leaves.Quad( F[0], F[1], F[2], F[3] ); Leaves.Quad( B[3], B[2], B[1], B[0] );
                }
            }
            M.m_Stretches.clear();      // (a tube's stretches are for touching at the tube's own thickness: a tree touches with its box)
            Branches = int( Limbs.size() );
            return {};
        }
    }

    // -> true and the value, or false and why
    inline bool Formula( const std::string& Text, const std::map<std::string, float>& Values, float& Out, std::string& Why )
    {
        details::eval E{ Values, Text.c_str(), {} };
        Out = E.Sum();
        E.Skip();
        if( E.m_Error.empty() && *E.m_p ) E.m_Error = std::format( "'{}' is not expected here", *E.m_p );
        Why = E.m_Error;
        return Why.empty() && std::isfinite( Out );
    }

    //----------------------------------------------------------------------------------------------
    // The cut: a convex solid (the cutter) taken away from a closed one (the target). Both are in the model's space already.
    // What is left of the target's own faces keeps their material; the new faces, which are the cutter's faces inside the
    // target seen from the other side, wear the cutter's. No face has a lasting number: the result is made anew every time.
    // The contract for shapes: xLION_Docs areas/art/plans/shape_contract_2026-12-30.md
    //----------------------------------------------------------------------------------------------
    namespace details
    {
        inline constexpr float cut_on_v   = 1e-5f;      // nearer a plane than this is on it
        inline constexpr float cut_weld_v = 3e-5f;      // corners nearer each other than this stand in one place
        inline constexpr float cut_flat_v = 1e-4f;      // a face of the one this near the plane of a face of the other shares it

        struct plane { vec3 m_N = {}; float m_D = 0; float At( const vec3& P ) const { return Dot( m_N, P ) - m_D; } };
        using poly = std::vector<corner>;

        inline corner Between( const corner& A, const corner& B, float t )
        {
            corner C;
            C.m_Pos       = Add( A.m_Pos, Mul( Sub( B.m_Pos, A.m_Pos ), t ) );
            C.m_Normal    = Norm( Add( Mul( A.m_Normal, 1 - t ), Mul( B.m_Normal, t ) ) );
            C.m_isWrapped = A.m_isWrapped && B.m_isWrapped;
            C.m_U         = A.m_U + ( B.m_U - A.m_U ) * t;
            C.m_V         = A.m_V + ( B.m_V - A.m_V ) * t;
            return C;
        }

        // A convex polygon in two: Front is what lies on the side the plane's normal points to, Back the rest.
        // A polygon that only touches the plane goes whole to the side it is on; one that lies in the plane goes to Front, or to
        // Back when the caller says so.
        inline void Split( const poly& P, const plane& Pl, poly& Front, poly& Back, bool InPlaneIsBack = false )
        {
            Front.clear(); Back.clear();
            const std::size_t n = P.size();
            float d[16]; if( n > 16 ) { Front = P; return; }
            bool anyF = false, anyB = false;
            for( std::size_t i = 0; i < n; ++i ) { d[i] = Pl.At( P[i].m_Pos ); anyF = anyF || d[i] > cut_on_v; anyB = anyB || d[i] < -cut_on_v; }
            if( !anyB && !anyF ) { ( InPlaneIsBack ? Back : Front ) = P; return; }
            if( !anyB ) { Front = P; return; }
            if( !anyF ) { Back = P; return; }
            for( std::size_t i = 0; i < n; ++i )
            {
                const std::size_t j = ( i + 1 ) % n;
                if( d[i] >= -cut_on_v ) Front.push_back( P[i] );
                if( d[i] <=  cut_on_v ) Back.push_back( P[i] );
                if( ( d[i] > cut_on_v && d[j] < -cut_on_v ) || ( d[i] < -cut_on_v && d[j] > cut_on_v ) )
                {
                    const corner C = Between( P[i], P[j], d[i] / ( d[i] - d[j] ) );
                    Front.push_back( C ); Back.push_back( C );
                }
            }
        }

        inline float Area( const poly& P )
        {
            float a = 0;
            for( std::size_t i = 1; i + 1 < P.size(); ++i ) a += 0.5f * Len( Cross( Sub( P[i].m_Pos, P[0].m_Pos ), Sub( P[i + 1].m_Pos, P[0].m_Pos ) ) );
            return a;
        }

        // Places: every position gets the number of the place it stands in; positions nearer than cut_weld_v share one
        struct places
        {
            std::unordered_map<std::uint64_t, std::vector<std::int32_t>> m_Cells;
            std::vector<vec3>                                            m_At;
            static constexpr float cell_v = 4 * cut_weld_v;
            static std::uint64_t Key( std::int64_t x, std::int64_t y, std::int64_t z ) { return ( std::uint64_t( x & 0x1FFFFF ) << 42 ) | ( std::uint64_t( y & 0x1FFFFF ) << 21 ) | std::uint64_t( z & 0x1FFFFF ); }
            std::int32_t Of( const vec3& P )
            {
                const std::int64_t c[3] = { std::int64_t( std::floor( P[0] / cell_v ) ), std::int64_t( std::floor( P[1] / cell_v ) ), std::int64_t( std::floor( P[2] / cell_v ) ) };
                for( std::int64_t x = -1; x <= 1; ++x ) for( std::int64_t y = -1; y <= 1; ++y ) for( std::int64_t z = -1; z <= 1; ++z )
                    if( auto It = m_Cells.find( Key( c[0] + x, c[1] + y, c[2] + z ) ); It != m_Cells.end() )
                        for( auto i : It->second ) { const vec3 D = Sub( m_At[std::size_t( i )], P ); if( Dot( D, D ) <= cut_weld_v * cut_weld_v ) return i; }
                m_At.push_back( P ); m_Cells[Key( c[0], c[1], c[2] )].push_back( std::int32_t( m_At.size() - 1 ) );
                return std::int32_t( m_At.size() - 1 );
            }
        };

        // How many sides of triangles have no triangle on their other side: 0 for a closed solid
        inline std::size_t OpenSides( const solid& So )
        {
            places Pl; std::vector<std::int32_t> At( So.m_Corners.size() );
            for( std::size_t i = 0; i < So.m_Corners.size(); ++i ) At[i] = Pl.Of( So.m_Corners[i].m_Pos );
            std::map<std::pair<std::int32_t, std::int32_t>, int> Sides;
            for( auto& T : So.m_Triangles ) for( int k = 0; k < 3; ++k )
            {
                const auto a = At[std::size_t( T[k] )], b = At[std::size_t( T[( k + 1 ) % 3] )];
                if( a != b ) ++Sides[{ a, b }];
            }
            std::size_t n = 0;
            for( auto& [S, c] : Sides ) { auto It = Sides.find( { S.second, S.first } ); if( It == Sides.end() || It->second != c ) ++n; }
            return n;
        }

        // m3 inside a closed solid
        inline float MeshVolume( const solid& So )
        {
            double v = 0;
            for( auto& T : So.m_Triangles )
            {
                const auto& A = So.m_Corners[std::size_t( T[0] )].m_Pos; const auto& B = So.m_Corners[std::size_t( T[1] )].m_Pos; const auto& C = So.m_Corners[std::size_t( T[2] )].m_Pos;
                v += double( A[0] ) * ( double( B[1] ) * C[2] - double( B[2] ) * C[1] ) - double( A[1] ) * ( double( B[0] ) * C[2] - double( B[2] ) * C[0] ) + double( A[2] ) * ( double( B[0] ) * C[1] - double( B[1] ) * C[0] );
            }
            return float( v / 6.0 );
        }

        // Is the point inside the closed solid? A ray from it crosses the skin an odd number of times.
        // A ray that grazes a side of a triangle proves nothing, so another direction is tried.
        inline bool Inside( const solid& So, const vec3& P )
        {
            static constexpr double dirs_v[4][3] = { { 0.573, 0.611, 0.546 }, { -0.431, 0.717, 0.548 }, { 0.659, -0.343, 0.669 }, { -0.277, -0.531, -0.801 } };
            for( int iDir = 0; iDir < 4; ++iDir )
            {
                const double* D = dirs_v[iDir]; int n = 0; bool Grazed = false;
                for( auto& T : So.m_Triangles )
                {
                    const auto& A = So.m_Corners[std::size_t( T[0] )].m_Pos; const auto& B = So.m_Corners[std::size_t( T[1] )].m_Pos; const auto& C = So.m_Corners[std::size_t( T[2] )].m_Pos;
                    const double e1[3] = { double( B[0] ) - A[0], double( B[1] ) - A[1], double( B[2] ) - A[2] }, e2[3] = { double( C[0] ) - A[0], double( C[1] ) - A[1], double( C[2] ) - A[2] };
                    const double h[3]  = { D[1] * e2[2] - D[2] * e2[1], D[2] * e2[0] - D[0] * e2[2], D[0] * e2[1] - D[1] * e2[0] };
                    const double det   = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2];
                    const double scale = std::sqrt( ( e1[0] * e1[0] + e1[1] * e1[1] + e1[2] * e1[2] ) * ( e2[0] * e2[0] + e2[1] * e2[1] + e2[2] * e2[2] ) );
                    if( std::abs( det ) < 1e-9 * scale ) continue;                                      // the ray runs along the triangle
                    const double s[3]  = { double( P[0] ) - A[0], double( P[1] ) - A[1], double( P[2] ) - A[2] };
                    const double u     = ( s[0] * h[0] + s[1] * h[1] + s[2] * h[2] ) / det;
                    const double q[3]  = { s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0] };
                    const double v     = ( D[0] * q[0] + D[1] * q[1] + D[2] * q[2] ) / det;
                    const double t     = ( e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2] ) / det;
                    if( t <= 0 || u < -1e-7 || v < -1e-7 || u + v > 1 + 1e-7 ) continue;
                    if( u < 1e-7 || v < 1e-7 || u + v > 1 - 1e-7 ) { Grazed = true; break; }
                    ++n;
                }
                if( !Grazed ) return ( n & 1 ) != 0;
            }
            return false;
        }

        // Do a stretch P..Q and a triangle, both lying in the plane with the normal N, meet? (Nothing keeps them apart along the
        // directions across the triangle's sides, across the stretch and along it.) Near is counted as meeting.
        inline bool StretchMeetsTriangle( const vec3& P, const vec3& Q, const vec3& A, const vec3& B, const vec3& C, const vec3& N )
        {
            const vec3 Axes[5] = { Cross( N, Sub( B, A ) ), Cross( N, Sub( C, B ) ), Cross( N, Sub( A, C ) ), Cross( N, Sub( Q, P ) ), Sub( Q, P ) };
            for( auto& X : Axes )
            {
                const float l = Len( X ); if( l < 1e-12f ) continue;
                const float a = Dot( A, X ) / l, b = Dot( B, X ) / l, c = Dot( C, X ) / l, p = Dot( P, X ) / l, q = Dot( Q, X ) / l;
                if( std::min( p, q ) > std::max( { a, b, c } ) + cut_weld_v || std::max( p, q ) < std::min( { a, b, c } ) - cut_weld_v ) return false;
            }
            return true;
        }

        // How much work one check may take. No text may hold the editor up: a check that goes over ends with a mistake that says
        // so, where it stood. (2026-12-30: a helper's cart held the editor for minutes at 20 GB. That fault is repaired; this is
        // for the next one nobody has seen.) Counted in pieces looked at, and in time for what the count does not catch.
        struct work_limits { double m_Seconds = 20; std::size_t m_Pieces = 200'000'000; std::size_t m_Corners = 2'000'000; std::size_t m_Triangles = 2'000'000; };
        inline work_limits& WorkLimits() { static work_limits L; return L; }
        struct work { std::chrono::steady_clock::time_point m_Until; std::size_t m_Pieces = 0, m_NextLook = 4096; bool m_bOver = false, m_bSaid = false; };
        inline work*& WorkNow() { static thread_local work* p = nullptr; return p; }
        inline bool WorkOver( std::size_t Pieces = 1 )
        {
            work* p = WorkNow(); if( !p ) return false;
            if( p->m_bOver ) return true;
            p->m_Pieces += Pieces;
            if( p->m_Pieces > WorkLimits().m_Pieces ) p->m_bOver = true;
            else if( p->m_Pieces >= p->m_NextLook ) { p->m_NextLook = p->m_Pieces + 4096; if( std::chrono::steady_clock::now() > p->m_Until ) p->m_bOver = true; }
            return p->m_bOver;
        }

        struct cut_report
        {
            bool m_bStopped  = false;       // it was more work than a check may take: the target is as it was
            bool m_bTookAway = false;       // some of the target is gone
            bool m_bNewFaces = false;       // the cutter left faces of its own inside the target
            bool m_bAllGone  = false;       // nothing of the target is left
        };

        // Takes C (convex, closed) away from T (closed). T's corners, triangles, materials a triangle and box are made anew.
        inline cut_report Cut( solid& T, const solid& C )
        {
            cut_report R;
            for( int a = 0; a < 3; ++a ) if( T.m_Box.m_Min[a] >= C.m_Box.m_Max[a] || C.m_Box.m_Min[a] >= T.m_Box.m_Max[a] ) return R;

            auto Pos = []( const solid& So, const std::array<std::int32_t, 3>& Tr, int k ) -> const vec3& { return So.m_Corners[std::size_t( Tr[std::size_t( k )] )].m_Pos; };
            auto PlaneOf = [&]( const solid& So, const std::array<std::int32_t, 3>& Tr ) { plane P; P.m_N = Norm( Cross( Sub( Pos( So, Tr, 1 ), Pos( So, Tr, 0 ) ), Sub( Pos( So, Tr, 2 ), Pos( So, Tr, 0 ) ) ) ); P.m_D = Dot( P.m_N, Pos( So, Tr, 0 ) ); return P; };
            auto BoxOf = [&]( const solid& So, const std::array<std::int32_t, 3>& Tr ) { box B{ Pos( So, Tr, 0 ), Pos( So, Tr, 0 ) }; B.Add( Pos( So, Tr, 1 ) ); B.Add( Pos( So, Tr, 2 ) ); return B; };
            auto Apart = []( const box& A, const box& B, float Tol ) { for( int a = 0; a < 3; ++a ) if( A.m_Min[a] > B.m_Max[a] + Tol || B.m_Min[a] > A.m_Max[a] + Tol ) return true; return false; };
            auto PolyOf = [&]( const solid& So, const std::array<std::int32_t, 3>& Tr ) { return poly{ So.m_Corners[std::size_t( Tr[0] )], So.m_Corners[std::size_t( Tr[1] )], So.m_Corners[std::size_t( Tr[2] )] }; };

            // The cutter as the room behind its planes, each plane once
            std::vector<plane> Planes;
            for( auto& Tr : C.m_Triangles )
            {
                const plane P = PlaneOf( C, Tr ); bool Have = false;
                for( auto& Q : Planes ) if( Dot( P.m_N, Q.m_N ) > 1 - 1e-6f && std::abs( P.m_D - Q.m_D ) < 1e-6f ) { Have = true; break; }
                if( !Have ) Planes.push_back( P );
            }

            poly Front, Back, In;
            struct piece { poly m_Poly; std::int32_t m_iMaterial; };
            std::vector<std::int32_t> Kept;         // triangles of the target that stay as they are
            std::vector<piece>        Pieces;       // what is new

            // 1. The target's skin outside the cutter. Plane after plane: what is in front of one is outside and stays; what is
            //    behind all of them is inside the cutter and goes.
            //    A face of the target that lies in a plane of the cutter: when both face the same way the cutter is flush with it
            //    from inside, and the face goes where the cutter's face covers it (a window exactly as thick as its wall goes
            //    right through). When they face each other the two only touch there, and the face stays.
            std::vector<poly> Outside;
            for( std::size_t i = 0; i < T.m_Triangles.size(); ++i )
            {
                const auto& Tr = T.m_Triangles[i];
                if( WorkOver() ) { R = {}; R.m_bStopped = true; return R; }
                if( Apart( BoxOf( T, Tr ), C.m_Box, 0 ) ) { Kept.push_back( std::int32_t( i ) ); continue; }
                In = PolyOf( T, Tr ); Outside.clear();
                const vec3 Faces = PlaneOf( T, Tr ).m_N;
                for( auto& Pl : Planes )
                {
                    Split( In, Pl, Front, Back, Dot( Faces, Pl.m_N ) > 0 );
                    if( !Front.empty() ) Outside.push_back( Front );
                    In = Back; if( In.empty() ) break;
                }
                if( In.size() < 3 || Area( In ) < 1e-9f ) { Kept.push_back( std::int32_t( i ) ); continue; }      // nothing of it is inside
                R.m_bTookAway = true;
                const std::int32_t iMaterial = T.m_TriMaterial.empty() ? T.m_iMaterial : T.m_TriMaterial[i];
                for( auto& O : Outside ) if( O.size() >= 3 ) Pieces.push_back( { O, iMaterial } );
            }

            // 2. The cutter's skin inside the target, seen from the other side. Each of its triangles is cut along every triangle of
            //    the target that goes through it; a piece is then wholly inside or wholly outside, and its middle says which.
            std::vector<poly> Frags, Next;
            for( auto& Tr : C.m_Triangles )
            {
                const box Bx = BoxOf( C, Tr );
                if( Apart( Bx, T.m_Box, 0 ) ) continue;
                Frags.assign( 1, PolyOf( C, Tr ) );
                for( auto& Tt : T.m_Triangles )
                {
                    if( Apart( BoxOf( T, Tt ), Bx, cut_weld_v ) ) continue;
                    const plane Pl = PlaneOf( T, Tt );
                    Next.clear();
                    for( auto& F : Frags )
                    {
                        // where the piece's rim goes through the plane: two places, when it does
                        vec3 X[2] = {}; int nX = 0; bool anyF = false, anyB = false;
                        for( std::size_t a = 0; a < F.size(); ++a )
                        {
                            const std::size_t b = ( a + 1 ) % F.size(); const float da = Pl.At( F[a].m_Pos ), db = Pl.At( F[b].m_Pos );
                            anyF = anyF || da > cut_on_v; anyB = anyB || da < -cut_on_v;
                            vec3 Here = {}; bool Is = false;
                            if( std::abs( da ) <= cut_on_v ) { Here = F[a].m_Pos; Is = true; }
                            else if( ( da > cut_on_v && db < -cut_on_v ) || ( da < -cut_on_v && db > cut_on_v ) ) { Here = Add( F[a].m_Pos, Mul( Sub( F[b].m_Pos, F[a].m_Pos ), da / ( da - db ) ) ); Is = true; }
                            if( !Is ) continue;
                            if( nX < 2 ) X[nX++] = Here; else if( Len( Sub( Here, X[0] ) ) > Len( Sub( X[1], X[0] ) ) ) X[1] = Here;
                        }
                        if( !anyF || !anyB || nX < 2 || !StretchMeetsTriangle( X[0], X[1], Pos( T, Tt, 0 ), Pos( T, Tt, 1 ), Pos( T, Tt, 2 ), Pl.m_N ) ) { Next.push_back( std::move( F ) ); continue; }
                        Split( F, Pl, Front, Back );
                        if( Front.size() >= 3 ) Next.push_back( Front );
                        if( Back.size() >= 3 )  Next.push_back( Back );
                    }
                    Frags.swap( Next );
                    if( WorkOver( Frags.size() ) || Frags.size() > WorkLimits().m_Corners ) { R = {}; R.m_bStopped = true; return R; }
                }
                std::size_t nIn = 0; std::vector<char> isIn( Frags.size(), 0 );
                for( std::size_t f = 0; f < Frags.size(); ++f )
                {
                    vec3 Mid = {}; for( auto& Co : Frags[f] ) Mid = Add( Mid, Co.m_Pos ); Mid = Mul( Mid, 1.0f / float( Frags[f].size() ) );
                    if( Area( Frags[f] ) <= 1e-10f ) continue;
                    // a piece that lies on the target's own skin is no new face: there the two are flush, or only touch
                    bool OnSkin = false;
                    for( auto& Tt : T.m_Triangles )
                    {
                        const plane Pl = PlaneOf( T, Tt );
                        if( std::abs( Pl.At( Mid ) ) > 2 * cut_on_v ) continue;
                        if( StretchMeetsTriangle( Mid, Mid, Pos( T, Tt, 0 ), Pos( T, Tt, 1 ), Pos( T, Tt, 2 ), Pl.m_N ) ) { OnSkin = true; break; }
                    }
                    if( !OnSkin && Inside( T, Mid ) ) { isIn[f] = 1; ++nIn; }
                }
                if( nIn == 0 ) continue;
                R.m_bNewFaces = true;
                auto Turned = []( poly P ) { std::reverse( P.begin(), P.end() ); for( auto& Co : P ) Co.m_Normal = Mul( Co.m_Normal, -1 ); return P; };
                if( nIn == Frags.size() ) Pieces.push_back( { Turned( PolyOf( C, Tr ) ), C.m_iMaterial } );       // all of it: the triangle as it was
                else for( std::size_t f = 0; f < Frags.size(); ++f ) if( isIn[f] ) Pieces.push_back( { Turned( Frags[f] ), C.m_iMaterial } );
            }
            if( !R.m_bTookAway && !R.m_bNewFaces ) return R;

            // 3. The new solid: the triangles that stayed, then the pieces as fans
            std::vector<corner> Corners = T.m_Corners;
            std::vector<std::array<std::int32_t, 3>> Tris; std::vector<std::int32_t> Mats; std::vector<char> isNew( Corners.size(), 0 );
            for( auto i : Kept ) { Tris.push_back( T.m_Triangles[std::size_t( i )] ); Mats.push_back( T.m_TriMaterial.empty() ? T.m_iMaterial : T.m_TriMaterial[std::size_t( i )] ); }
            for( auto& Pc : Pieces )
            {
                const auto First = std::int32_t( Corners.size() );
                for( auto& Co : Pc.m_Poly ) { Corners.push_back( Co ); isNew.push_back( 1 ); }
                for( std::int32_t k = 1; k + 1 < std::int32_t( Pc.m_Poly.size() ); ++k ) { Tris.push_back( { First, First + k, First + k + 1 } ); Mats.push_back( Pc.m_iMaterial ); }
            }

            // 4. One place for corners that meet, no triangle without area, and no corner in the middle of a neighbour's side
            //    (through such a place the background shows as a row of bright points)
            places Pl; std::vector<std::int32_t> At( Corners.size() );
            for( std::size_t i = 0; i < Corners.size(); ++i ) At[i] = Pl.Of( Corners[i].m_Pos );
            std::set<std::int32_t> NewPlaces; for( std::size_t i = 0; i < Corners.size(); ++i ) if( isNew[i] ) NewPlaces.insert( At[i] );
            // (a cut line runs on to the far side of the triangle it crosses, so a new place can be far from the cutter)
            std::vector<std::int32_t> Close( NewPlaces.begin(), NewPlaces.end() );
            box Near{ { 1e30f, 1e30f, 1e30f }, { -1e30f, -1e30f, -1e30f } }; for( auto p : Close ) Near.Add( Pl.m_At[std::size_t( p )] );
            auto Flat = [&]( std::int32_t a, std::int32_t b, std::int32_t c )
            {
                if( At[std::size_t( a )] == At[std::size_t( b )] || At[std::size_t( b )] == At[std::size_t( c )] || At[std::size_t( a )] == At[std::size_t( c )] ) return true;
                const vec3& A = Pl.m_At[std::size_t( At[std::size_t( a )] )]; const vec3& B = Pl.m_At[std::size_t( At[std::size_t( b )] )]; const vec3& Cc = Pl.m_At[std::size_t( At[std::size_t( c )] )];
                const float Longest = std::max( { Len( Sub( B, A ) ), Len( Sub( Cc, B ) ), Len( Sub( A, Cc ) ) } );
                return Len( Cross( Sub( B, A ), Sub( Cc, A ) ) ) < cut_weld_v * Longest;        // lower than a weld is wide
            };
            std::vector<std::array<std::int32_t, 3>> Done; std::vector<std::int32_t> DoneMats;
            // A triangle still to look at, and the places that have divided it or one it came out of. A place divides a triangle
            // once: the pieces that hold the spot have it as a corner, and for the others it is at most a weld away by chance.
            // Without this list two places a little further apart than a weld handed one triangle to and fro for ever
            // (a cart's rim with twelve thin cuts, 2026-12-30: the editor stood still and took 20 GB).
            struct open { std::array<std::int32_t, 3> m_Tr; std::int32_t m_Mat; std::vector<std::int32_t> m_Used; bool m_bStays = false; };
            std::vector<open> Open;
            for( std::size_t i = 0; i < Tris.size(); ++i ) Open.push_back( { Tris[i], Mats[i], {}, i < Kept.size() } );       // what the target had before stays: a splinter of an earlier cut closes its skin
            auto Same = [&]( std::int32_t a, std::int32_t b, std::int32_t c ) { return At[std::size_t( a )] == At[std::size_t( b )] || At[std::size_t( b )] == At[std::size_t( c )] || At[std::size_t( a )] == At[std::size_t( c )]; };
            std::vector<char> Gone( Pl.m_At.size(), 0 );        // a place that was laid onto its neighbour
            auto FlatAt = [&]( const vec3& A, const vec3& B, const vec3& Cc )
            {
                const float Longest = std::max( { Len( Sub( B, A ) ), Len( Sub( Cc, B ) ), Len( Sub( A, Cc ) ) } );
                return Len( Cross( Sub( B, A ), Sub( Cc, A ) ) ) < cut_weld_v * Longest;
            };
            while( !Open.empty() )
            {
                open O = std::move( Open.back() ); Open.pop_back();
                if( WorkOver( 1 + Close.size() / 64 ) || Corners.size() > WorkLimits().m_Corners ) { R = {}; R.m_bStopped = true; return R; }
                const auto Tr = O.m_Tr; const auto Mat = O.m_Mat;
                // Without area it goes, and its neighbour is divided at the corner in the middle. Not so a splinter that came out of a
                // dividing: the place that made it divides its neighbours no more, so the splinter itself has to close the skin there.
                if( Same( Tr[0], Tr[1], Tr[2] ) || ( !O.m_bStays && Flat( Tr[0], Tr[1], Tr[2] ) ) ) continue;
                box Bx{ Corners[std::size_t( Tr[0] )].m_Pos, Corners[std::size_t( Tr[0] )].m_Pos }; Bx.Add( Corners[std::size_t( Tr[1] )].m_Pos ); Bx.Add( Corners[std::size_t( Tr[2] )].m_Pos );
                bool Was = false;
                if( !Apart( Bx, Near, cut_weld_v ) ) for( auto p : Close )
                {
                    if( Gone[std::size_t( p )] ) continue;
                    const vec3 V = Pl.m_At[std::size_t( p )];
                    bool Out = false; for( int a = 0; a < 3; ++a ) Out = Out || V[a] < Bx.m_Min[a] - cut_weld_v || V[a] > Bx.m_Max[a] + cut_weld_v;
                    if( Out ) continue;
                    if( At[std::size_t( Tr[0] )] == p || At[std::size_t( Tr[1] )] == p || At[std::size_t( Tr[2] )] == p ) continue;
                    if( std::find( O.m_Used.begin(), O.m_Used.end(), p ) != O.m_Used.end() ) continue;
                    for( int k = 0; k < 3 && !Was; ++k )
                    {
                        const std::int32_t ia = Tr[std::size_t( k )], ib = Tr[std::size_t( ( k + 1 ) % 3 )], ic = Tr[std::size_t( ( k + 2 ) % 3 )];
                        const vec3 A = Pl.m_At[std::size_t( At[std::size_t( ia )] )], B = Pl.m_At[std::size_t( At[std::size_t( ib )] )], Cc = Pl.m_At[std::size_t( At[std::size_t( ic )] )];
                        const vec3 E = Sub( B, A );
                        const float t = Dot( Sub( V, A ), E ) / Dot( E, E );
                        if( t <= 0 || t >= 1 || Len( Sub( V, Add( A, Mul( E, t ) ) ) ) > cut_weld_v ) continue;
                        // So near an end of the side that the piece at that end would have no area: the place is that end. It is
                        // laid onto it everywhere at once, so every triangle that met there still meets its neighbours.
                        const bool AtA = FlatAt( A, V, Cc ) && Len( Sub( V, A ) ) <= 8 * cut_weld_v, AtB = FlatAt( V, B, Cc ) && Len( Sub( V, B ) ) <= 8 * cut_weld_v;
                        if( AtA || AtB )
                        {
                            const std::int32_t To = At[std::size_t( AtA ? ia : ib )];
                            for( auto& a : At ) if( a == p ) a = To;
                            Gone[std::size_t( p )] = 1;
                            Open.push_back( std::move( O ) );
                            Was = true; break;
                        }
                        corner Co = Between( Corners[std::size_t( ia )], Corners[std::size_t( ib )], t ); Co.m_Pos = V;
                        const auto iNew = std::int32_t( Corners.size() ); Corners.push_back( Co ); At.push_back( p );
                        O.m_Used.push_back( p );
                        Open.push_back( { { ia, iNew, ic }, Mat, O.m_Used, true } ); Open.push_back( { { iNew, ib, ic }, Mat, std::move( O.m_Used ), true } );
                        Was = true;
                    }
                    if( Was ) break;
                }
                if( !Was ) { Done.push_back( Tr ); DoneMats.push_back( Mat ); }
            }

            // A triangle that stands alone, with no neighbour on any of its three sides, closes nothing: it is a splinter of the
            // cutter's skin that was judged inside where it only lies along the target's skin (0.5 mm wide on the cart's rim). It goes.
            {
                std::map<std::pair<std::int32_t, std::int32_t>, int> Sides;
                auto Lives = [&]( const std::array<std::int32_t, 3>& Tr ) { return !Same( Tr[0], Tr[1], Tr[2] ); };
                for( auto& Tr : Done ) if( Lives( Tr ) ) for( std::size_t k = 0; k < 3; ++k ) Sides[{ At[std::size_t( Tr[k] )], At[std::size_t( Tr[( k + 1 ) % 3] )] }]++;
                for( std::size_t i = 0; i < Done.size(); ++i )
                {
                    const auto& Tr = Done[i]; if( !Lives( Tr ) ) continue;
                    int Alone = 0; for( std::size_t k = 0; k < 3; ++k ) Alone += Sides.count( { At[std::size_t( Tr[( k + 1 ) % 3] )], At[std::size_t( Tr[k] )] } ) ? 0 : 1;
                    if( Alone == 3 ) Done[i] = { Tr[0], Tr[0], Tr[0] };        // without area: left out below
                }
            }

            // 5. Only the corners that are used, each standing exactly in its place. The triangles of one material stand together
            //    (the model compiler makes one piece of mesh a material, and takes a solid's triangles in that order).
            std::vector<std::int32_t> NewIndex( Corners.size(), -1 );
            T.m_Corners.clear(); T.m_Triangles.clear(); T.m_TriMaterial.clear();
            bool OneMaterial = true;
            std::vector<std::size_t> Order( Done.size() ); for( std::size_t i = 0; i < Order.size(); ++i ) Order[i] = i;
            std::stable_sort( Order.begin(), Order.end(), [&]( std::size_t a, std::size_t b ) { return DoneMats[a] < DoneMats[b]; } );
            for( std::size_t i : Order )
            {
                std::array<std::int32_t, 3> Tr = Done[i];
                if( Same( Tr[0], Tr[1], Tr[2] ) ) continue;     // a place laid onto its neighbour can leave a finished triangle with two corners in one place
                for( auto& c : Tr )
                {
                    auto& n = NewIndex[std::size_t( c )];
                    if( n < 0 ) { n = std::int32_t( T.m_Corners.size() ); corner Co = Corners[std::size_t( c )]; Co.m_Pos = Pl.m_At[std::size_t( At[std::size_t( c )] )]; T.m_Corners.push_back( Co ); }
                    c = n;
                }
                T.m_Triangles.push_back( Tr ); T.m_TriMaterial.push_back( DoneMats[i] ); OneMaterial = OneMaterial && DoneMats[i] == T.m_iMaterial;
            }
            if( OneMaterial ) T.m_TriMaterial.clear();
            if( T.m_Triangles.empty() ) { R.m_bAllGone = true; return R; }
            T.m_Box = { T.m_Corners[0].m_Pos, T.m_Corners[0].m_Pos };
            for( auto& Co : T.m_Corners ) T.m_Box.Add( Co.m_Pos );
            return R;
        }

        // For collision and touching: the target's boxes without the room the cutter takes, seen as a box in each target box's own
        // directions (a round or turned cutter leaves a square opening a little larger than the hole: a ball that fits the hole passes).
        inline void CutBoxes( solid& T, const solid& C )
        {
            std::vector<obox> Out;
            for( auto& B : T.m_Boxes )
            {
                vec3 Lo = { 1e30f, 1e30f, 1e30f }, Hi = { -1e30f, -1e30f, -1e30f };
                for( auto& Co : C.m_Corners ) { const vec3 d = Sub( Co.m_Pos, B.m_C ); for( int a = 0; a < 3; ++a ) { const float v = Dot( d, B.m_Axis[std::size_t( a )] ); Lo[a] = std::min( Lo[a], v ); Hi[a] = std::max( Hi[a], v ); } }
                bool Meets = true;
                for( int a = 0; a < 3; ++a ) { Lo[a] = std::max( Lo[a], -B.m_Half[a] ); Hi[a] = std::min( Hi[a], B.m_Half[a] ); Meets = Meets && Hi[a] - Lo[a] > touch_tolerance_v; }
                if( !Meets ) { Out.push_back( B ); continue; }
                // slabs: beside the opening along the first direction, then above and below it, then before and behind it
                vec3 From = Mul( B.m_Half, -1 ), To = B.m_Half;
                for( int a = 0; a < 3; ++a )
                {
                    for( int Side = 0; Side < 2; ++Side )
                    {
                        vec3 F = From, t = To;
                        if( Side == 0 ) t[a] = Lo[a]; else F[a] = Hi[a];
                        if( t[a] - F[a] <= touch_tolerance_v ) continue;
                        obox P = B; P.m_Half = Mul( Sub( t, F ), 0.5f );
                        for( int k = 0; k < 3; ++k ) P.m_C = Add( P.m_C, Mul( B.m_Axis[std::size_t( k )], 0.5f * ( F[k] + t[k] ) ) );
                        Out.push_back( P );
                    }
                    From[a] = Lo[a]; To[a] = Hi[a];
                }
            }
            T.m_Boxes = std::move( Out );
            T.m_Pieces.clear();
            for( auto& B : T.m_Boxes )
            {
                box Bx{ B.m_C, B.m_C };
                for( int k = 0; k < 8; ++k ) { vec3 P = B.m_C; for( int a = 0; a < 3; ++a ) P = Add( P, Mul( B.m_Axis[std::size_t( a )], ( ( k >> a ) & 1 ? 1.0f : -1.0f ) * B.m_Half[a] ) ); Bx.Add( P ); }
                T.m_Pieces.push_back( Bx );
            }
        }
    }

    //----------------------------------------------------------------------------------------------
    // Evaluate: the parameters (with a slider's values over them), every part's shape and copies, the checks
    //----------------------------------------------------------------------------------------------
    // The part a line of the file stands for: "drawer1/front" came out of the line "drawer1"
    inline std::string LinePartOf( const std::string& Name ) { const auto i = Name.find( '/' ); return i == std::string::npos ? Name : Name.substr( 0, i ); }

    // One file used in another. A part of shape "use" with the Arg file is taken out of S, and the parts of that file are put in
    // its place. Read: file name as written -> "" and the source of that file with its own uses already expanded, or what is wrong.
    // -> "" or what is wrong, said about the part that uses.
    // The first version is narrow on purpose (areas/art/plans/shape_contract_2026-12-30.md, "One file used in another"):
    // the used model is placed by Pos and turned round Y only; it has no Mirror, On, Repeat, Group or Hinge of its own line, and
    // a file with hinges cannot be used yet.
    inline std::string ExpandUses( source& S, const std::function<std::string( const std::string&, source& )>& Read )
    {
        bool Any = false; for( auto& P : S.m_Parts ) Any |= P.m_Shape == "use";
        if( !Any ) return {};
        auto isName = []( const std::string& N ) { if( N.empty() || std::isdigit( static_cast<unsigned char>( N[0] ) ) ) return false; for( char c : N ) if( !( std::isalnum( static_cast<unsigned char>( c ) ) || c == '_' ) ) return false; return true; };
        // every name of Names that stands in the formula gets Pre in front
        auto Rewrite = []( const std::string& F, const std::set<std::string>& Names, const std::string& Pre )
        {
            std::string Out;
            for( std::size_t i = 0; i < F.size(); )
            {
                const auto c = static_cast<unsigned char>( F[i] );
                if( !( std::isalpha( c ) || c == '_' ) )
                {
                    // a number may hold letters (1e-3): pass it whole
                    if( std::isdigit( c ) || c == '.' ) { std::size_t j = i; while( j < F.size() && ( std::isalnum( static_cast<unsigned char>( F[j] ) ) || F[j] == '.' || ( ( F[j] == '-' || F[j] == '+' ) && ( F[j - 1] == 'e' || F[j - 1] == 'E' ) && j > i ) ) ) ++j; Out += F.substr( i, j - i ); i = j; continue; }
                    Out += F[i++]; continue;
                }
                std::size_t j = i; while( j < F.size() && ( std::isalnum( static_cast<unsigned char>( F[j] ) ) || F[j] == '_' ) ) ++j;
                const std::string N = F.substr( i, j - i );
                if( Names.count( N ) ) Out += Pre;
                Out += N; i = j;
            }
            return Out;
        };

        std::vector<part> Parts;
        std::vector<arg>  Args;
        std::set<std::string> UseNames;
        for( auto& P : S.m_Parts ) if( P.m_Shape == "use" ) UseNames.insert( P.m_Name );
        for( auto& R : S.m_Repeats ) if( UseNames.count( R.m_Part ) ) return std::format( "part '{}' is a used file, and a Repeat cannot copy one yet: write a second line that uses the file", R.m_Part );
        for( auto& G : S.m_Groups ) for( auto& W : details::Words( G.m_Parts ) ) if( UseNames.count( W ) ) return std::format( "group '{}' names '{}', which is a used file: a group cannot hold one yet", G.m_Name, W );
        for( auto& H : S.m_Hinges ) for( auto& W : details::Words( H.m_Parts ) ) if( UseNames.count( W ) ) return std::format( "hinge '{}' names '{}', which is a used file: a hinge cannot hold one yet", H.m_Name, W );
        for( auto& A : S.m_Args ) if( !UseNames.count( A.m_Part ) ) Args.push_back( A );

        for( auto& P : S.m_Parts )
        {
            if( P.m_Shape != "use" ) { Parts.push_back( P ); continue; }
            const std::string Where = std::format( "part '{}'", P.m_Name );
            if( !isName( P.m_Name ) ) return std::format( "{} uses a file, so its name is put in front of that file's names: it may hold letters, digits and _ only, and not start with a digit", Where );
            std::string File, If; std::map<std::string, std::string> Sets;
            for( auto& A : S.m_Args ) if( A.m_Part == P.m_Name )
            {
                if( A.m_Name == "file" ) File = A.m_Value;
                else if( A.m_Name == "if" ) If = A.m_Value;
                else if( A.m_Name == "cuts" || A.m_Name == "collide" ) return std::format( "{}: the Arg {} cannot stand on a used file; it belongs to a part inside that file", Where, A.m_Name );
                else if( Sets.count( A.m_Name ) ) return std::format( "{}: the Arg {} is there twice", Where, A.m_Name );
                else Sets[A.m_Name] = A.m_Value;
            }
            if( File.empty() ) return std::format( "{}: the shape use needs the Arg file, the parts file it is made from (next to this one, or a path from this one's folder)", Where );
            for( int a = 0; a < 3; ++a ) if( P.m_Size[a] != "0" ) return std::format( "{}: a used file has its own size; write Size \"0\" \"0\" \"0\" and change its inputs with Arg lines", Where );
            if( P.m_Rot[0] != "0" || P.m_Rot[2] != "0" ) return std::format( "{}: a used file can be turned round Y only for now; its Rot must be \"0\" \"<degrees>\" \"0\"", Where );
            if( !details::Words( P.m_Mirror ).empty() ) return std::format( "{}: a used file cannot be mirrored yet; its Mirror must be \"-\"", Where );
            if( !details::Words( P.m_On ).empty() ) return std::format( "{}: a used file has no On of its own; its On must be \"-\". The check that nothing floats still holds for every part in it", Where );
            if( P.m_Material != "-" ) return std::format( "{}: a used file brings its own materials; its Material must be \"-\". A material of this file with the same name as one of the used file replaces it", Where );

            source C;
            if( auto Err = Read( File, C ); !Err.empty() ) return std::format( "{} uses '{}', {}", Where, File, Err );
            if( !C.m_Hinges.empty() ) return std::format( "{} uses '{}', which has a hinge ('{}'): a file with hinges cannot be used in another yet", Where, File, C.m_Hinges[0].m_Name );

            const std::string PreV = P.m_Name + "__", PreP = P.m_Name + "/";
            std::set<std::string> Names; std::string Inputs;
            for( auto& Pa : C.m_Params ) { Names.insert( Pa.m_Name ); Inputs += ( Inputs.empty() ? "" : ", " ) + Pa.m_Name; }
            for( auto& V : C.m_Values )  Names.insert( V.m_Name );
            for( auto& [N, F] : Sets ) if( !std::any_of( C.m_Params.begin(), C.m_Params.end(), [&]( auto& Pa ){ return Pa.m_Name == N; } ) )
                return std::format( "{}: '{}' has no input '{}'. Its inputs: {}", Where, File, N, Inputs.empty() ? "none" : Inputs );
            auto Re  = [&]( const std::string& F ) { return Rewrite( F, Names, PreV ); };
            auto Re3 = [&]( const text3& T ) { return text3{ Re( T[0] ), Re( T[1] ), Re( T[2] ) }; };
            auto PreWords = [&]( const std::string& L ) { std::string Out; for( auto& W : details::Words( L ) ) { Out += ( Out.empty() ? "" : " " ) + PreP + W; } return Out.empty() ? std::string( "-" ) : Out; };

            const int iUse = int( S.m_Used.size() );
            S.m_Used.push_back( { P.m_Name, File, -1, P.m_Pos, P.m_Rot[1] } );
            for( auto& U : C.m_Used ) S.m_Used.push_back( { PreP + U.m_Part, U.m_File, U.m_iOuter < 0 ? iUse : U.m_iOuter + iUse + 1, Re3( U.m_Pos ), Re( U.m_Turn ) } );
            for( auto& Pa : C.m_Params )
            {
                const bool isSet = Sets.count( Pa.m_Name ) != 0;
                S.m_Values.push_back( { PreV + Pa.m_Name, isSet ? "(" + Sets[Pa.m_Name] + ")" : std::format( "{}", Pa.m_Value ) } );
                if( isSet ) S.m_Limits.push_back( { PreV + Pa.m_Name, std::format( "{}: the input '{}' of '{}'", Where, Pa.m_Name, File ), Pa.m_Min, Pa.m_Max } );
            }
            for( auto& V : C.m_Values )  S.m_Values.push_back( { PreV + V.m_Name, Re( V.m_Formula ) } );
            for( auto& L : C.m_Limits )  S.m_Limits.push_back( { PreV + L.m_Value, L.m_What, L.m_Min, L.m_Max } );
            for( auto& Mt : C.m_Materials ) if( !std::any_of( S.m_Materials.begin(), S.m_Materials.end(), [&]( auto& Have ){ return Have.m_Name == Mt.m_Name; } ) )
            {
                S.m_Materials.push_back( Mt );
                for( auto& F : C.m_Finishes ) if( F.m_Material == Mt.m_Name ) S.m_Finishes.push_back( F );
            }
            for( auto& Pr : C.m_Profiles ) S.m_Profiles.push_back( { PreP + Pr.m_Name, Re( Pr.m_R ), Re( Pr.m_Y ) } );
            for( auto& Pt : C.m_Paths )    S.m_Paths.push_back( { PreP + Pt.m_Name, Re3( Pt.m_Point ) } );
            for( auto Cp : C.m_Parts )
            {
                Cp.m_Name = PreP + Cp.m_Name; Cp.m_Size = Re3( Cp.m_Size ); Cp.m_Pos = Re3( Cp.m_Pos ); Cp.m_Rot = Re3( Cp.m_Rot );
                // where it stands is the using file's matter: "floor" is dropped, the names are the used file's own
                std::string On;
                for( auto& W : details::Words( Cp.m_On ) )
                {
                    if( W == "floor" ) continue;
                    const auto c = W.find( ':' );
                    On += ( On.empty() ? "" : " " ) + ( c == std::string::npos ? PreP + W : W.substr( 0, c + 1 ) + PreP + W.substr( c + 1 ) );
                }
                Cp.m_On = On.empty() ? "-" : On;
                Cp.m_iUse = Cp.m_iUse < 0 ? iUse : Cp.m_iUse + iUse + 1;
                Parts.push_back( std::move( Cp ) );
            }
            std::set<std::string> HasIf;
            for( auto A : C.m_Args )
            {
                A.m_Part = PreP + A.m_Part;
                if( A.m_Name == "cuts" ) A.m_Value = PreWords( A.m_Value );
                else if( A.m_Name == "profile" || A.m_Name == "path" ) A.m_Value = PreP + A.m_Value;
                else A.m_Value = Re( A.m_Value );
                if( A.m_Name == "if" ) { HasIf.insert( A.m_Part ); if( !If.empty() ) A.m_Value = "(" + If + ")*(" + A.m_Value + ")"; }
                Args.push_back( std::move( A ) );
            }
            if( !If.empty() ) for( auto& Cp : C.m_Parts ) if( !HasIf.count( PreP + Cp.m_Name ) ) Args.push_back( { PreP + Cp.m_Name, "if", If } );
            for( auto R : C.m_Repeats ) { R.m_Part = PreP + R.m_Part; R.m_Count = Re( R.m_Count ); R.m_Step = Re3( R.m_Step ); R.m_Turn = Re( R.m_Turn ); S.m_Repeats.push_back( std::move( R ) ); }
            for( auto G : C.m_Groups )  { G.m_Name = PreP + G.m_Name; G.m_Parts = PreWords( G.m_Parts ); G.m_Pos = Re3( G.m_Pos ); G.m_Count = Re( G.m_Count ); G.m_Step = Re3( G.m_Step ); G.m_Turn = Re( G.m_Turn ); S.m_Groups.push_back( std::move( G ) ); }
            // Its lamps come with it: named like its parts, placed and turned with the use (Evaluate), and gone when the use's if is 0
            for( auto L : C.m_Lights )
            {
                L.m_Name = PreP + L.m_Name; if( !L.m_On.empty() && L.m_On != "-" ) L.m_On = PreP + L.m_On;
                L.m_At = Re3( L.m_At ); L.m_Color = Re3( L.m_Color ); L.m_Intensity = Re( L.m_Intensity ); L.m_Radius = Re( L.m_Radius );
                if( !L.m_If.empty() ) L.m_If = Re( L.m_If );
                if( !If.empty() ) L.m_If = L.m_If.empty() ? If : "(" + If + ")*(" + L.m_If + ")";
                L.m_iUse = L.m_iUse < 0 ? iUse : L.m_iUse + iUse + 1;
                S.m_Lights.push_back( std::move( L ) );
            }
            S.m_Files.push_back( File );
            for( auto& F : C.m_Files ) S.m_Files.push_back( F );
            S.m_Version = std::max( S.m_Version, C.m_Version );
        }
        S.m_Parts = std::move( Parts );
        S.m_Args  = std::move( Args );
        return {};
    }

    inline model Evaluate( const source& S, const std::map<std::string, float>& Sliders = {} )
    {
        using namespace details;
        model M;
        auto Bad = [&]( std::string Text ) { M.m_Errors.push_back( std::move( Text ) ); };

        // one check, one allowance of work (a check inside a check shares its allowance)
        work Work; Work.m_Until = std::chrono::steady_clock::now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>( std::chrono::duration<double>( WorkLimits().m_Seconds ) );
        struct work_scope { work* m_pOld; bool m_bMine; work_scope( work& W ) : m_pOld( WorkNow() ), m_bMine( WorkNow() == nullptr ) { if( m_bMine ) WorkNow() = &W; } ~work_scope() { if( m_bMine ) WorkNow() = m_pOld; } } WorkScope( Work );

        std::map<std::string, float> Values;
        for( auto& P : S.m_Params )
        {
            float v = P.m_Value;
            if( auto It = Sliders.find( P.m_Name ); It != Sliders.end() ) v = Snap( P, It->second );
            if( P.m_Step < 0 ) Bad( std::format( "parameter '{}': Step {} is below zero (0 = any value, 1 = whole steps from Min)", P.m_Name, P.m_Step ) );
            if( Reserved( P.m_Name ) ) Bad( std::format( "parameter '{}': that name cannot be used", P.m_Name ) );
            if( Values.count( P.m_Name ) ) Bad( std::format( "parameter '{}' is there twice", P.m_Name ) );
            if( P.m_Min > P.m_Max ) Bad( std::format( "parameter '{}': Min {} is above Max {}", P.m_Name, P.m_Min, P.m_Max ) );
            else if( v < P.m_Min || v > P.m_Max ) Bad( std::format( "parameter '{}' is {}, outside its range {} to {}", P.m_Name, v, P.m_Min, P.m_Max ) );
            Values[P.m_Name] = v;
        }
        // Named values: worked out once, in the order they are written; each may use the parameters and the values above it
        for( auto& V : S.m_Values )
        {
            if( Reserved( V.m_Name ) ) { Bad( std::format( "value '{}': that name cannot be used", V.m_Name ) ); continue; }
            if( Values.count( V.m_Name ) ) { Bad( std::format( "value '{}': there is already a parameter or a value with that name", V.m_Name ) ); continue; }
            float v = 0; std::string Why;
            if( !Formula( V.m_Formula, Values, v, Why ) ) { Bad( std::format( "value '{}', Formula \"{}\": {} (a value may use the parameters and the values written above it)", V.m_Name, V.m_Formula, Why.empty() ? "not a number" : Why ) ); continue; }
            Values[V.m_Name] = v;
        }
        for( auto& [Name, v] : Sliders ) if( !std::any_of( S.m_Params.begin(), S.m_Params.end(), [&]( auto& P ){ return P.m_Name == Name; } ) ) Bad( std::format( "'{}' is not a parameter of this model", Name ) );
        // An input of a used file, set by this one, stays inside what the used file allows
        for( auto& L : S.m_Limits ) if( auto It = Values.find( L.m_Value ); It != Values.end() && ( It->second < L.m_Min - 1.0e-6f || It->second > L.m_Max + 1.0e-6f ) )
            Bad( std::format( "{} is {}, outside what that file allows ({} to {})", L.m_What, It->second, L.m_Min, L.m_Max ) );

        // A warning: a parameter or a value whose name stands in no formula of the file. It changes nothing, which is seldom meant
        // (a board was deleted and its slider stayed). The value 'colliders' is read by the collision shapes, not by a formula.
        {
            std::set<std::string> Used;
            auto Names = [&]( const std::string& Text )
            {
                for( std::size_t i = 0; i < Text.size(); )
                {
                    const unsigned char c = static_cast<unsigned char>( Text[i] );
                    if( !( std::isalpha( c ) || c == '_' ) ) { ++i; continue; }
                    std::size_t j = i; while( j < Text.size() && ( std::isalnum( static_cast<unsigned char>( Text[j] ) ) || Text[j] == '_' ) ) ++j;
                    Used.insert( Text.substr( i, j - i ) ); i = j;
                }
            };
            auto Names3 = [&]( const text3& T ) { for( auto& t : T ) Names( t ); };
            Names3( S.m_Size );
            for( auto& V : S.m_Values )   Names( V.m_Formula );
            for( auto& P : S.m_Profiles ) { Names( P.m_R ); Names( P.m_Y ); }
            for( auto& P : S.m_Paths )    Names3( P.m_Point );
            for( auto& P : S.m_Parts )    { Names3( P.m_Size ); Names3( P.m_Pos ); Names3( P.m_Rot ); }
            for( auto& A : S.m_Args )     if( A.m_Name != "cuts" ) Names( A.m_Value );
            for( auto& R : S.m_Repeats )  { Names( R.m_Count ); Names3( R.m_Step ); Names( R.m_Turn ); }
            for( auto& H : S.m_Hinges )   { Names3( H.m_At ); Names( H.m_Angle ); Names( H.m_Min ); Names( H.m_Max ); }
            for( auto& L : S.m_Lights )   { Names3( L.m_At ); Names3( L.m_Color ); Names( L.m_Intensity ); Names( L.m_Radius ); }
            for( auto& G : S.m_Groups )   { Names3( G.m_Pos ); Names( G.m_Count ); Names3( G.m_Step ); Names( G.m_Turn ); }
            for( auto& U : S.m_Used )     { Names3( U.m_Pos ); Names( U.m_Turn ); }
            if( !S.m_Used.empty() ) for( auto& V : S.m_Values ) if( V.m_Name.find( "__" ) != std::string::npos ) Used.insert( V.m_Name );      // a used file's own names: its own matter
            for( auto& P : S.m_Params ) if( !Used.count( P.m_Name ) ) M.m_Warnings.push_back( std::format( "parameter '{}' changes nothing: no formula in the file uses it", P.m_Name ) );
            for( auto& V : S.m_Values ) if( !Used.count( V.m_Name ) && V.m_Name != "colliders" ) M.m_Warnings.push_back( std::format( "value '{}' changes nothing: no formula in the file uses it", V.m_Name ) );
        }

        static const char* const axis_v[3] = { "X", "Y", "Z" };
        // -> false when a formula is bad; says where
        auto Number = [&]( const std::string& Text, float& Out, const std::string& Where ) -> bool
        {
            std::string Why;
            if( Formula( Text, Values, Out, Why ) ) return true;
            Bad( std::format( "{} \"{}\": {}", Where, Text, Why.empty() ? "not a number" : Why ) );
            return false;
        };
        auto Three = [&]( const text3& Text, vec3& Out, const std::string& Where ) -> bool
        {
            bool Ok = true;
            for( int a = 0; a < 3; ++a ) Ok = Number( Text[a], Out[a], std::format( "{} {}", Where, axis_v[a] ) ) && Ok;
            return Ok;
        };

        // Args, repeats, profiles and paths must name things that exist
        for( std::size_t i = 0; i < S.m_Finishes.size(); ++i )
        {
            auto& F = S.m_Finishes[i];
            if( !std::any_of( S.m_Materials.begin(), S.m_Materials.end(), [&]( auto& Mt ){ return Mt.m_Name == F.m_Material; } ) ) Bad( std::format( "Finish: '{}' is not a material of the Material record", F.m_Material ) );
            for( std::size_t j = 0; j < i; ++j ) if( S.m_Finishes[j].m_Material == F.m_Material ) Bad( std::format( "Finish: the material '{}' has two finishes", F.m_Material ) );
            // (the graphics thread, 2026-12-29: a see-through material's glow is multiplied by its opacity, so a lit pane comes out dim)
            if( F.m_Glow > 0.0f && F.m_Opacity < 1.0f ) Bad( std::format( "Finish of '{}': it glows and is see-through at once, and the glow would be dimmed by the opacity. Make the lit part solid, or put a solid lit part behind clear glass", F.m_Material ) );
            if( !( F.m_Glow >= 0.0f && F.m_Glow <= 1.0f ) ) Bad( std::format( "Finish of '{}': Glow {} is outside 0 to 1 (0 not lit, above 0 lit by itself)", F.m_Material, F.m_Glow ) );
            if( !( F.m_Opacity >= 0.02f && F.m_Opacity <= 1.0f ) ) Bad( std::format( "Finish of '{}': Opacity {} is outside 0.02 to 1 (1 solid, below 1 see-through; a part nobody should see is left out with if)", F.m_Material, F.m_Opacity ) );
            for( float v : { F.m_R, F.m_G, F.m_B, F.m_Rough, F.m_Metal } ) if( !( v >= 0.0f && v <= 1.0f ) ) { Bad( std::format( "Finish of '{}': {} is outside 0 to 1 (colour, Rough and Metal all go from 0 to 1)", F.m_Material, v ) ); break; }
        }

        // Where each used file stands: its floor's middle, and its turn round Y
        std::vector<vec3> UsePos( S.m_Used.size(), vec3{ 0, 0, 0 } ); std::vector<float> UseTurn( S.m_Used.size(), 0.0f );
        for( std::size_t i = 0; i < S.m_Used.size(); ++i )
        {
            const std::string Where = std::format( "part '{}'", S.m_Used[i].m_Part );
            Three( S.m_Used[i].m_Pos, UsePos[i], Where + " Pos" ); Number( S.m_Used[i].m_Turn, UseTurn[i], Where + " Rot Y" );
        }

        std::map<std::string, int> PartIndex;
        for( std::size_t i = 0; i < S.m_Parts.size(); ++i )
        {
            const auto& N = S.m_Parts[i].m_Name;
            if( N.empty() || N == "floor" || N == "-" ) Bad( std::format( "part {}: it needs a name, and 'floor' and '-' are taken", i ) );
            else if( PartIndex.count( N ) ) Bad( std::format( "part '{}' is there twice", N ) );
            else PartIndex[N] = int(i);
        }
        for( auto& A : S.m_Args )    if( !PartIndex.count( A.m_Part ) ) Bad( std::format( "the Arg record names part '{}', which is not a part", A.m_Part ) );
        for( auto& R : S.m_Repeats ) if( !PartIndex.count( R.m_Part ) ) Bad( std::format( "the Repeat record names part '{}', which is not a part", R.m_Part ) );

        // Groups: parts that repeat together as one thing. Made where they are written, then moved by Pos, then repeated.
        struct gcopy { vec3 m_Off; float m_Turn; };
        std::map<std::string, std::vector<gcopy>> GroupOf;      // a part's name -> the copies of its group
        {
            std::set<std::string> Seen;
            for( auto& G : S.m_Groups )
            {
                const std::string Where = std::format( "group '{}'", G.m_Name );
                if( G.m_Name.empty() || !Seen.insert( G.m_Name ).second ) { Bad( std::format( "{}: a group needs a name of its own", Where ) ); continue; }
                float Count = 1, TurnDeg = 0; vec3 GPos = {}, Step = {};
                const bool Good = Number( G.m_Count, Count, Where + ", Count" ) & Three( G.m_Pos, GPos, Where + ", Pos" ) & Three( G.m_Step, Step, Where + ", Step" ) & Number( G.m_Turn, TurnDeg, Where + ", Turn" );
                if( !Good ) continue;
                if( std::abs( Count - std::round( Count ) ) > 1e-3f || Count < 1 || Count > 1000 ) { Bad( std::format( "{}: Count \"{}\" is {}; it must be a whole number, 1 to 1000 (floor(...) and round(...) make one)", Where, G.m_Count, Count ) ); continue; }
                std::vector<gcopy> L;
                for( int k = 0; k < int( std::round( Count ) ); ++k ) L.push_back( { Add( GPos, Mul( Step, float(k) ) ), TurnDeg * k } );
                const auto Names = Words( G.m_Parts );
                if( Names.empty() ) Bad( std::format( "{}: Parts names no part", Where ) );
                for( auto& N : Names )
                {
                    if( !PartIndex.count( N ) ) Bad( std::format( "{}: Parts names '{}', which is not a part", Where, N ) );
                    else if( GroupOf.count( N ) ) Bad( std::format( "{}: part '{}' is already in another group; a part can be in one", Where, N ) );
                    else GroupOf[N] = L;
                }
            }
        }

        // Hinges: parts written as they are at 0 degrees, turned together round a line. A part hangs on one hinge at most.
        std::map<std::string, int> HingeOf;                     // a part's name -> its hinge in M.m_Hinges
        {
            std::set<std::string> Seen;
            for( auto& H : S.m_Hinges )
            {
                const std::string Where = std::format( "hinge '{}'", H.m_Name );
                if( H.m_Name.empty() || !Seen.insert( H.m_Name ).second ) { Bad( std::format( "{}: a hinge needs a name of its own", Where ) ); continue; }
                hinge_at A; A.m_Name = H.m_Name;
                A.m_Axis = H.m_Axis == "x" ? 0 : H.m_Axis == "y" ? 1 : H.m_Axis == "z" ? 2 : -1;
                if( A.m_Axis < 0 ) { Bad( std::format( "{}: Axis '{}' is not x, y or z (the line it turns round goes through At and points along that axis)", Where, H.m_Axis ) ); continue; }
                const bool Good = Three( H.m_At, A.m_At, Where + ", At" ) & Number( H.m_Angle, A.m_Angle, Where + ", Angle" ) & Number( H.m_Min, A.m_Min, Where + ", Min" ) & Number( H.m_Max, A.m_Max, Where + ", Max" );
                if( !Good ) continue;
                if( A.m_Min > A.m_Max ) { Bad( std::format( "{}: Min {} is above Max {}", Where, A.m_Min, A.m_Max ) ); continue; }
                if( A.m_Angle < A.m_Min - 1e-3f || A.m_Angle > A.m_Max + 1e-3f ) { Bad( std::format( "{}: Angle \"{}\" is {} degrees, outside what it may turn, {} to {}", Where, H.m_Angle, A.m_Angle, A.m_Min, A.m_Max ) ); continue; }
                const auto Names = Words( H.m_Parts );
                if( Names.empty() ) Bad( std::format( "{}: Parts names no part", Where ) );
                for( auto& N : Names )
                {
                    if( !PartIndex.count( N ) ) Bad( std::format( "{}: Parts names '{}', which is not a part", Where, N ) );
                    else if( HingeOf.count( N ) ) Bad( std::format( "{}: part '{}' already hangs on another hinge; a part can hang on one", Where, N ) );
                    else HingeOf[N] = int( M.m_Hinges.size() );
                }
                M.m_Hinges.push_back( A );
            }
        }

        // The lights the model carries: checked here, used by whoever places the model (the mesh itself holds none)
        {
            std::set<std::string> Seen;
            std::size_t nLit = 0;
            for( auto& L : S.m_Lights )
            {
                const std::string Where = std::format( "light '{}'", L.m_Name );
                // a lamp out of a used file that is switched off there (the use's Arg if is 0) is not in the model
                if( !L.m_If.empty() ) { float On = 1; if( !Number( L.m_If, On, Where + ", the if of the file it comes with" ) ) continue; if( On == 0 ) continue; }
                if( ++nLit == 9 ) Bad( "the model has more than 8 lights; a model carries 8 at most (each one costs in every level it is placed in). Lamps of the files it uses count too" );
                if( L.m_Name.empty() || !Seen.insert( L.m_Name ).second ) { Bad( std::format( "{}: a light needs a name of its own", Where ) ); continue; }
                light_at A; A.m_Name = L.m_Name; A.m_On = L.m_On;
                const bool Good = Three( L.m_At, A.m_At, Where + ", At" ) & Three( L.m_Color, A.m_Color, Where + ", Color" ) & Number( L.m_Intensity, A.m_Intensity, Where + ", Intensity" ) & Number( L.m_Radius, A.m_Radius, Where + ", Radius" );
                if( !Good ) continue;
                if( L.m_On != "-" && !L.m_On.empty() )
                {
                    if( !PartIndex.count( L.m_On ) ) { Bad( std::format( "{}: On names '{}', which is not a part (write the part the light sits on, or \"-\" for none)", Where, L.m_On ) ); continue; }
                    if( HingeOf.count( L.m_On ) ) A.m_iHinge = HingeOf[L.m_On];
                    if( A.m_iHinge >= 0 )      // it hangs on a hinge with its part: turned round the hinge's line, as the part's corners are
                    {
                        const auto& H = M.m_Hinges[std::size_t( A.m_iHinge )]; vec3 Deg = { 0, 0, 0 }; Deg[H.m_Axis] = H.m_Angle;
                        const vec3 R = details::Turn( vec3{ A.m_At[0] - H.m_At[0], A.m_At[1] - H.m_At[1], A.m_At[2] - H.m_At[2] }, Deg );
                        A.m_At = { H.m_At[0] + R[0], H.m_At[1] + R[1], H.m_At[2] + R[2] };
                    }
                }
                // out of a used file: turned and placed with that file, from the innermost use outwards (as its parts are)
                for( int u = L.m_iUse; u >= 0 && u < int( S.m_Used.size() ); u = S.m_Used[std::size_t( u )].m_iOuter )
                    A.m_At = details::Add( details::Turn( A.m_At, { 0, UseTurn[std::size_t( u )], 0 } ), UsePos[std::size_t( u )] );
                bool Ok = true;
                for( int c = 0; c < 3; ++c ) if( A.m_Color[c] < 0 || A.m_Color[c] > 1 ) Ok = false;
                if( !Ok ) { Bad( std::format( "{}: Color is {} {} {}; each of red, green, blue is 0 to 1 (a flame: 1 0.75 0.4)", Where, A.m_Color[0], A.m_Color[1], A.m_Color[2] ) ); continue; }
                if( A.m_Intensity <= 0 || A.m_Intensity > 100 ) { Bad( std::format( "{}: Intensity \"{}\" is {}; it must be above 0, up to 100 (a lantern: 4)", Where, L.m_Intensity, A.m_Intensity ) ); continue; }
                if( A.m_Radius <= 0 || A.m_Radius > 50 ) { Bad( std::format( "{}: Radius \"{}\" is {} m; it must be above 0, up to 50 (no light reaches farther than this; a lantern: 5)", Where, L.m_Radius, A.m_Radius ) ); continue; }
                if( A.m_At[1] < 0 ) { Bad( std::format( "{}: At is {} m below the floor", Where, -A.m_At[1] ) ); continue; }
                M.m_Lights.push_back( A );
            }
        }

        std::map<std::string, std::vector<int>> ByPart;         // a part's name -> its solids

        // A part that is in a group is made once for each copy of the group, and k is that copy's number: its Size, its Pos, its
        // Rot and its Args may use it, so the copies of a group can differ (each step of a stair, each shelf of a case).
        static const std::vector<gcopy> one_v{ { { 0, 0, 0 }, 0 } };
        std::vector<std::array<std::size_t, 2>> Passes;        // a part, and which copy of its group
        for( std::size_t iPart = 0; iPart < S.m_Parts.size(); ++iPart )
        {
            const auto It = GroupOf.find( S.m_Parts[iPart].m_Name );
            for( std::size_t k = 0; k < ( It == GroupOf.end() ? std::size_t( 1 ) : It->second.size() ); ++k ) Passes.push_back( { iPart, k } );
        }
        std::size_t nBadBefore = 0, nNamed = 0;
        for( const auto [iPart, iPass] : Passes )
        {
            const auto& P = S.m_Parts[iPart];
            if( !PartIndex.count( P.m_Name ) || PartIndex[P.m_Name] != int(iPart) ) continue;
            ByPart[P.m_Name];
            const bool inGroup = GroupOf.count( P.m_Name ) != 0;
            const auto& GCopies = inGroup ? GroupOf[P.m_Name] : one_v;
            if( iPass == 0 ) { nBadBefore = M.m_Errors.size(); nNamed = 0; }
            else if( M.m_Errors.size() != nBadBefore ) continue;        // what is wrong with it was said for its first copy
            Values.erase( "k" ); if( inGroup ) Values["k"] = float( iPass );
            const std::string Where = std::format( "part '{}'", P.m_Name );
            bool Ok = true;

            // This part's args, each used once and known to the shape
            std::map<std::string, std::string> Args;
            for( auto& A : S.m_Args ) if( A.m_Part == P.m_Name )
            {
                if( Args.count( A.m_Name ) ) { Bad( std::format( "{}: Arg '{}' is there twice", Where, A.m_Name ) ); Ok = false; }
                Args[A.m_Name] = A.m_Value;
            }
            auto Allowed = [&]( std::initializer_list<const char*> Names )
            {
                for( auto& [Name, Value] : Args )
                {
                    bool Found = Name == "if" || Name == "collide" || Name == "cuts" || Name == "grain";
                    for( auto p : Names ) Found = Found || Name == p;
                    if( !Found ) { std::string L = "if, collide, cuts, grain"; for( auto p : Names ) { L += ", "; L += p; } Bad( std::format( "{}: a {} has no Arg '{}' (it has: {})", Where, P.m_Shape, Name, L ) ); Ok = false; }
                }
            };
            auto ArgNumber = [&]( const char* pName, float Default, float Lo, float Hi ) -> float
            {
                auto It = Args.find( pName ); if( It == Args.end() ) return Default;
                float v = Default;
                if( !Number( It->second, v, std::format( "{}, Arg {}", Where, pName ) ) ) { Ok = false; return Default; }
                if( v < Lo || v > Hi ) { Bad( std::format( "{}: Arg {} is {}, it must be {} to {}", Where, pName, v, Lo, Hi ) ); Ok = false; return Default; }
                return v;
            };

            // if: a part that is switched off is simply not there
            if( auto It = Args.find( "if" ); It != Args.end() )
            {
                float v = 1; if( !Number( It->second, v, Where + ", Arg if" ) ) continue;
                if( v == 0 ) { Allowed( { "sides", "top", "profile", "sweep", "path", "bend", "section", "bevel", "round", "hole", "taper", "turn", "seed", "levels", "trunk", "branches", "angle", "length" } ); continue; }
            }

            vec3 Size = {}, Pos = {}, Rot = {};
            Ok = Three( P.m_Size, Size, Where + ", Size" ) && Ok;
            // Pos and Rot may use i, the number of the copy (0 for a part without a Repeat)
            auto PosRot = [&]( int i, vec3& OutPos, vec3& OutRot )
            {
                Values["i"] = float(i);
                const bool Good = Three( P.m_Pos, OutPos, Where + ", Pos" ) & Three( P.m_Rot, OutRot, Where + ", Rot" );
                Values.erase( "i" );
                return Good;
            };
            Ok = PosRot( 0, Pos, Rot ) && Ok;
            vec3 EndA = { 0, 0, 0 }, EndB = { 0, 0, 0 };

            mesh Mesh; float PlateArea = 0;
            mesh LeafMesh; int iLeafMaterial = -1;       // a tree's leaf cards: a second solid of the same part, in another material
            const bool isTube = P.m_Shape == "tube";
            if( Ok ) for( int a = 0; a < 3; ++a )
            {
                if( isTube && a > 0 ) { if( Size[a] != 0 ) { Bad( std::format( "{}: a tube's Size is its thickness and then \"0\" \"0\"", Where ) ); Ok = false; } continue; }
                if( Size[a] <= 0 ) { Bad( std::format( "{}, Size {} \"{}\" is {}: a size must be above 0", Where, axis_v[a], P.m_Size[a], Size[a] ) ); Ok = false; }
            }

            if( P.m_Shape == "box" )
            {
                Allowed( { "bevel", "round" } );
                const float Bevel = ArgNumber( "bevel", 0, 0, 1000 );
                const float Round = ArgNumber( "round", 1, 1, 8 );
                if( Ok && Bevel * 2 >= std::min( { Size[0], Size[1], Size[2] } ) ) { Bad( std::format( "{}: Arg bevel is {} m, and the part is only {} m at its thinnest; a bevel must be less than half of that", Where, Bevel, std::min( { Size[0], Size[1], Size[2] } ) ) ); Ok = false; }
                if( Ok && Round != 1 && Bevel <= 0 ) { Bad( std::format( "{}: Arg round is {} and there is no bevel: round says in how many strips the bevel turns, so give the part a bevel too (its radius in metres)", Where, Round ) ); Ok = false; }
                if( Ok && Round != 1 && Round != 2 && Round != 4 && Round != 6 && Round != 8 ) { Bad( std::format( "{}: Arg round is {}: write 1 (the plain bevel, one flat strip), or 2, 4, 6 or 8 strips for a rounder edge", Where, Round ) ); Ok = false; }
                if( Ok ) { if( Bevel > 0 && Round > 1 ) RoundBox( Mesh, Size, Bevel, int( Round ) ); else if( Bevel > 0 ) BevelBox( Mesh, Size, Bevel ); else Box( Mesh, Size ); }
            }
            else if( P.m_Shape == "cyl" )
            {
                Allowed( { "sides", "top", "bevel", "hole", "sweep" } );
                const int   Sides = int( ArgNumber( "sides", 16, 3, 128 ) );
                const float Top   = ArgNumber( "top", 1, 0, 100 );
                const float Bevel = ArgNumber( "bevel", 0, 0, 1000 );
                const float Hole  = ArgNumber( "hole", 0, 0, 0.98f );       // the hole's width as a part of the outer width: a pipe, a rim, a round wall
                const float Sweep = ArgNumber( "sweep", 360, 1, 360 );      // less than all the way round: a piece of cake, or with a hole a box bent round
                // A bevel cuts the two rims at 45 degrees: Bevel metres off the height and off the radius, as a part of the radius
                const float hy = Size[1] * 0.5f, Thin = std::min( { Size[0], Size[1], Size[2] } ), In = Bevel / std::max( 1e-6f, 0.25f * ( Size[0] + Size[2] ) );
                if( Ok && Bevel * 2 >= Thin ) { Bad( std::format( "{}: Arg bevel is {} m, and the part is only {} m at its thinnest; a bevel must be less than half of that", Where, Bevel, Thin ) ); Ok = false; }
                if( Ok && Top > 1 ) { Bad( std::format( "{}: Arg top is {}; it is the top's width as a part of the bottom's, 0 to 1 (turn the part over for a wider top)", Where, Top ) ); Ok = false; }
                if( Ok && Hole > 0 && Hole + In + 0.01f >= Top ) { Bad( std::format( "{}: Arg hole is {} and the top is {} of the width{}: the hole must be narrower than the top, or no wall is left", Where, Hole, Top, Bevel > 0 ? " (less its bevel)" : "" ) ); Ok = false; }
                if( Ok )
                {
                    // from the bottom's inner end outward, up the side, and back in along the top
                    std::vector<std::array<float, 2>> Outline = { { Hole, -hy } };
                    if( Bevel > 0 ) { Outline.push_back( { 1 - In, -hy } ); Outline.push_back( { 1, -hy + Bevel } ); } else Outline.push_back( { 1, -hy } );
                    if( Bevel > 0 && Top - In > 0.01f ) { Outline.push_back( { Top, hy - Bevel } ); Outline.push_back( { Top - In, hy } ); } else Outline.push_back( { Top, hy } );      // a point, or nearly: no rim to cut
                    Outline.push_back( { Hole, hy } );
                    if( Hole > 0 ) Outline.push_back( { Hole, -hy } );      // the wall of the hole
                    Turned( Mesh, Outline, Size[0] * 0.5f, Size[2] * 0.5f, Sides, Sweep );
                    if( Sweep < 359.999f ) TurnedEnds( Mesh, Outline, Size[0] * 0.5f, Size[2] * 0.5f, Sweep );
                }
            }
            else if( P.m_Shape == "wedge" )
            {
                Allowed( { "top" } );
                const float Top = ArgNumber( "top", 0, 0, 1 );
                if( Ok ) Wedge( Mesh, Size, Top );
            }
            else if( P.m_Shape == "ring" )
            {
                Allowed( { "sides", "section" } );
                const int Sides   = int( ArgNumber( "sides", 24, 3, 128 ) );
                const int Section = int( ArgNumber( "section", 8, 3, 32 ) );
                if( Ok && ( Size[1] * 2 >= Size[0] || Size[1] * 2 >= Size[2] ) ) { Bad( std::format( "{}: a ring's Size is its outer width, the thickness of its bar, its outer depth; the bar ({}) must be under half of the width and the depth, or there is no hole", Where, Size[1] ) ); Ok = false; }
                if( Ok )
                {
                    // The bar's round section sits inside the outer width; along Z it is squeezed with the ring when the ring is oval
                    const float a = Size[1] / Size[0], c = 1 - a;
                    std::vector<std::array<float, 2>> Outline;
                    for( int k = 0; k <= Section; ++k ) { const float f = pi_v * ( -0.5f + 2.0f * float( k % Section ) / float( Section ) ); Outline.push_back( { c + a * std::cos( f ), Size[1] * 0.5f * std::sin( f ) } ); }
                    Turned( Mesh, Outline, Size[0] * 0.5f, Size[2] * 0.5f, Sides, 360 );
                }
            }
            else if( P.m_Shape == "sphere" )
            {
                Allowed( { "sides" } );
                const int Sides = int( ArgNumber( "sides", 16, 4, 128 ) );
                std::vector<std::array<float, 2>> Outline;
                for( int k = 0; k <= Sides / 2; ++k ) { const float t = pi_v * float(k) / float( Sides / 2 ); Outline.push_back( { std::sin(t), -std::cos(t) * Size[1] * 0.5f } ); }
                if( Ok ) Turned( Mesh, Outline, Size[0] * 0.5f, Size[2] * 0.5f, Sides, 360 );
            }
            else if( P.m_Shape == "lathe" )
            {
                Allowed( { "sides", "sweep", "profile" } );
                const int   Sides = int( ArgNumber( "sides", 24, 3, 128 ) );
                const float Sweep = ArgNumber( "sweep", 360, 1, 360 );
                std::vector<std::array<float, 2>> Outline;
                if( auto It = Args.find( "profile" ); It == Args.end() ) { Bad( std::format( "{}: a lathe needs an Arg 'profile' that names an outline of the Profile record", Where ) ); Ok = false; }
                else
                {
                    for( auto& Pt : S.m_Profiles ) if( Pt.m_Name == It->second )
                    {
                        float r = 0, y = 0;
                        const bool Both = Number( Pt.m_R, r, std::format( "profile '{}', R", Pt.m_Name ) ) & Number( Pt.m_Y, y, std::format( "profile '{}', Y", Pt.m_Name ) );
                        if( !Both ) { Ok = false; continue; }
                        if( r < 0 || r > 1 || y < 0 || y > 1 ) { Bad( std::format( "profile '{}': the point {} {} is outside 0 to 1 (R is a part of the half width, Y a part of the height)", Pt.m_Name, r, y ) ); Ok = false; }
                        Outline.push_back( { r, ( y - 0.5f ) * Size[1] } );
                    }
                    if( Outline.size() < 2 ) { Bad( std::format( "{}: profile '{}' has fewer than 2 points in the Profile record", Where, It->second ) ); Ok = false; }
                }
                // An outline that does not end on the axis leaves the shape open there: seen from inside it would be a hole (a lampshade
                // from above). It gets its inside: the same outline back again, 2 mm nearer the axis, which faces the other way. Two skins
                // in one place would fight each other for every picture element. It costs its triangles twice.
                if( Ok )
                {
                    const bool Loop = std::abs( Outline.front()[0] - Outline.back()[0] ) < 1e-6f && std::abs( Outline.front()[1] - Outline.back()[1] ) < 1e-6f;
                    if( !Loop && ( Outline.front()[0] > 1e-6f || Outline.back()[0] > 1e-6f ) )
                    {
                        const float In = 0.002f / std::max( 1e-4f, 0.5f * std::min( Size[0], Size[2] ) );
                        std::vector<std::array<float, 2>> Inside;
                        for( int k = int( Outline.size() ) - 1; k >= 0; --k ) Inside.push_back( { std::max( 0.0f, Outline[std::size_t( k )][0] - In ), Outline[std::size_t( k )][1] } );
                        Turned( Mesh, Inside, Size[0] * 0.5f, Size[2] * 0.5f, Sides, Sweep );
                    }
                }
                if( Ok ) Turned( Mesh, Outline, Size[0] * 0.5f, Size[2] * 0.5f, Sides, Sweep );
            }
            else if( P.m_Shape == "plate" )
            {
                // A flat outline pushed out: the Profile's points are places on the plate's face, R across its width (0 the left
                // edge, 1 the right) and Y up its height, joined in the order written and closed by itself; Size Z is how thick.
                Allowed( { "profile" } );
                std::vector<std::array<float, 2>> Outline;
                if( auto It = Args.find( "profile" ); It == Args.end() ) { Bad( std::format( "{}: a plate needs an Arg 'profile' that names its outline in the Profile record", Where ) ); Ok = false; }
                else
                {
                    for( auto& Pt : S.m_Profiles ) if( Pt.m_Name == It->second )
                    {
                        float r = 0, y = 0;
                        const bool Both = Number( Pt.m_R, r, std::format( "profile '{}', R", Pt.m_Name ) ) & Number( Pt.m_Y, y, std::format( "profile '{}', Y", Pt.m_Name ) );
                        if( !Both ) { Ok = false; continue; }
                        if( r < 0 || r > 1 || y < 0 || y > 1 ) { Bad( std::format( "profile '{}': the point {} {} is outside 0 to 1 (for a plate R is a part of the width, Y a part of the height)", Pt.m_Name, r, y ) ); Ok = false; }
                        Outline.push_back( { ( r - 0.5f ) * Size[0], ( y - 0.5f ) * Size[1] } );
                    }
                    if( Outline.size() > 3 && std::abs( Outline.front()[0] - Outline.back()[0] ) < 1e-6f && std::abs( Outline.front()[1] - Outline.back()[1] ) < 1e-6f ) Outline.pop_back();
                    if( Ok && Outline.size() < 3 ) { Bad( std::format( "{}: profile '{}' has fewer than 3 points in the Profile record; a plate's outline needs at least a triangle", Where, It->second ) ); Ok = false; }
                    if( Ok && Outline.size() > 256 ) { Bad( std::format( "{}: profile '{}' has {} points; a plate's outline takes up to 256", Where, It->second, Outline.size() ) ); Ok = false; }
                }
                for( std::size_t q = 0; q < Outline.size(); ++q ) { const auto& a = Outline[q]; const auto& c = Outline[( q + 1 ) % Outline.size()]; PlateArea += 0.5f * ( a[0] * c[1] - c[0] * a[1] ); }
                PlateArea = std::abs( PlateArea );
                if( Ok && !Plate( Mesh, Outline, Size[2] ) ) { Bad( std::format( "{}: its outline crosses itself or has no area; the points go round the plate once, each joined to the next", Where ) ); Ok = false; }
            }
            else if( isTube )
            {
                Allowed( { "sides", "path", "bend", "taper", "turn" } );
                const int   Sides = int( ArgNumber( "sides", 12, 3, 64 ) );
                const float Bend  = ArgNumber( "bend", 0, 0, 100 );
                const float Taper = ArgNumber( "taper", 1, 0.02f, 10 );     // the thickness at the far end as a part of the thickness at the start
                const float TurnS = ArgNumber( "turn", 0, -360, 360 );      // the section turned round the tube: sides 4 with turn 45 is a square beam lying flat
                std::vector<vec3> Points;
                if( auto It = Args.find( "path" ); It == Args.end() ) { Bad( std::format( "{}: a tube needs an Arg 'path' that names a line of the Path record", Where ) ); Ok = false; }
                else
                {
                    for( auto& Pt : S.m_Paths ) if( Pt.m_Name == It->second )
                    {
                        vec3 V = {};
                        if( !Three( Pt.m_Point, V, std::format( "path '{}', Point", Pt.m_Name ) ) ) { Ok = false; continue; }
                        if( !Points.empty() && Len( Sub( V, Points.back() ) ) < 1e-5f ) { Bad( std::format( "path '{}': two points after one another are the same", Pt.m_Name ) ); Ok = false; continue; }
                        Points.push_back( V );
                    }
                    if( Points.size() < 2 ) { Bad( std::format( "{}: path '{}' has fewer than 2 points in the Path record", Where, It->second ) ); Ok = false; }
                }
                if( Ok ) { Tube( Mesh, Points, Size[0] * 0.5f, Bend, Sides, Taper, TurnS ); EndA = Points.front(); EndB = Points.back(); }
            }
            else if( P.m_Shape == "tree" )
            {
                Allowed( { "seed", "levels", "sides", "trunk", "branches", "angle", "length", "bend", "leaves" } );
                details::tree_desc D;
                D.m_Seed   = int( ArgNumber( "seed", 1, 1, 99999 ) );
                D.m_Levels = int( ArgNumber( "levels", 2, 1, 4 ) );
                D.m_Sides  = int( ArgNumber( "sides", 8, 3, 24 ) );
                // A list: numbers or formulas with a space between them (so a formula in a list has no spaces of its own)
                auto ArgList = [&]( const char* pName, std::vector<float>& Out, std::size_t Least, std::size_t Most, float Lo, float Hi, const char* pWhat )
                {
                    auto It = Args.find( pName ); if( It == Args.end() ) return;
                    std::vector<float> L;
                    for( auto& W : Words( It->second ) ) { float v = 0; if( !Number( W, v, std::format( "{}, Arg {}", Where, pName ) ) ) { Ok = false; return; } L.push_back( v ); }
                    if( L.size() < Least || L.size() > Most ) { Bad( std::format( "{}: Arg {} has {} number{}, and it needs {}: {}", Where, pName, L.size(), L.size() == 1 ? "" : "s", Least == Most ? std::format( "{}", Least ) : std::format( "{} to {}", Least, Most ), pWhat ) ); Ok = false; return; }
                    for( float v : L ) if( v < Lo || v > Hi ) { Bad( std::format( "{}: Arg {} holds {}, and each number must be {} to {}: {}", Where, pName, v, Lo, Hi, pWhat ) ); Ok = false; return; }
                    Out = std::move( L );
                };
                const std::size_t nL = std::size_t( D.m_Levels );
                std::vector<float> Trunk = { D.m_Radius, D.m_First, D.m_Tip };
                ArgList( "trunk",    Trunk,        3, 3, 0.005f, 0.9f, "the trunk's radius at the floor as a part of the height, where the first branch leaves as a part of the height, a tip's thickness as a part of its start" );
                ArgList( "branches", D.m_Branches, nL, 4, 1, 8,        "how many children a limb has, one number for each level" );
                ArgList( "angle",    D.m_Angle,    nL, 4, 5, 120,      "degrees a child leaves its parent at, one number for each level" );
                ArgList( "length",   D.m_Length,   nL, 4, 0.1f, 1,     "a child's length as a part of its parent's (a child is not longer than its parent), one number for each level" );
                ArgList( "bend",     D.m_Bend,     3, 8, -0.5f, 0.5f,  "the curve: how far sideways the limb is at even places from root to tip, as a part of its length" );
                D.m_Radius = Trunk[0]; D.m_First = Trunk[1]; D.m_Tip = Trunk[2];
                if( Ok && D.m_Radius > 0.2f ) { Bad( std::format( "{}: Arg trunk's radius is {} of the height; a trunk is at most 0.2 of it", Where, D.m_Radius ) ); Ok = false; }
                // leaves "<a material of the file> <cards on each last limb>": the cards are a second solid of the part, in that material
                if( auto It = Args.find( "leaves" ); It != Args.end() )
                {
                    const auto W = Words( It->second ); float n = 0;
                    for( std::size_t i = 0; i < S.m_Materials.size() && !W.empty(); ++i ) if( S.m_Materials[i].m_Name == W[0] ) iLeafMaterial = int( i );
                    if( W.size() != 2 || iLeafMaterial < 0 ) { Bad( std::format( "{}: Arg leaves is \"{}\"; write a material of the Material record and how many cards each last limb has, as in \"leaf 3\" (a card is as large as that material's Size)", Where, It->second ) ); Ok = false; }
                    else if( !Number( W[1], n, std::format( "{}, Arg leaves", Where ) ) ) Ok = false;
                    else if( n < 1 || n > 12 || n != std::round( n ) ) { Bad( std::format( "{}: Arg leaves asks for {} cards on each last limb; it must be a whole number, 1 to 12", Where, n ) ); Ok = false; }
                    else { D.m_LeafCount = int( n ); D.m_LeafSize = S.m_Materials[std::size_t( iLeafMaterial )].m_Size; }
                }
                if( Ok )
                {
                    int nBranches = 0;
                    if( const std::string Why = details::Tree( Mesh, LeafMesh, Size, D, nBranches ); !Why.empty() ) { Bad( std::format( "{}: {}", Where, Why ) ); Ok = false; }
                }
            }
            else if( P.m_Shape == "use" ) { Bad( std::format( "{}: the file it uses was not read (a use is taken apart when the file is loaded)", Where ) ); Ok = false; }
            else { Bad( std::format( "{}: shape '{}' is not known (box, wedge, cyl, sphere, ring, lathe, plate, tube, tree, use)", Where, P.m_Shape ) ); Ok = false; }

            // A part with the Arg cuts takes away: it is not in the model, its shape is taken out of the parts the Arg names
            const bool isCutter = Args.count( "cuts" ) != 0;
            if( isCutter && Ok && P.m_Shape != "box" && P.m_Shape != "cyl" && P.m_Shape != "wedge" && P.m_Shape != "sphere" ) { Bad( std::format( "{}: a {} cannot take away (Arg cuts); a box, a wedge, a cyl and a sphere can", Where, P.m_Shape ) ); Ok = false; }
            if( isCutter && Ok && P.m_Shape == "cyl" && ( Args.count( "hole" ) || Args.count( "sweep" ) ) ) { Bad( std::format( "{}: a cyl with a hole or a sweep cannot take away (Arg cuts): what takes away must bulge nowhere inward", Where ) ); Ok = false; }
            if( isCutter && !Words( P.m_On ).empty() ) { Bad( std::format( "{}: it takes away (Arg cuts), so it stands on nothing; its On must be \"-\"", Where ) ); Ok = false; }

            int iMaterial = -1;
            for( std::size_t i = 0; i < S.m_Materials.size(); ++i ) if( S.m_Materials[i].m_Name == P.m_Material ) iMaterial = int(i);
            if( iMaterial < 0 ) { Bad( std::format( "{}: material '{}' is not in the Material record", Where, P.m_Material ) ); Ok = false; }

            // For collision: what plain shape the part is nearest to, how much room it takes, and what the file says about it
            int Round = 0; float Volume = Size[0] * Size[1] * Size[2];
            const float Collide = ArgNumber( "collide", -1, 0, 1 );
            const float Grain   = ArgNumber( "grain", -1, 0, 2 );
            if( Ok )
            {
                const bool isRoundXZ = std::abs( Size[0] - Size[2] ) <= 0.02f * std::max( Size[0], Size[2] );
                const float Disc = pi_v * 0.25f * Size[0] * Size[2];
                if( isTube ) { Round = 3; Volume = 0; for( auto& St : Mesh.m_Stretches ) Volume += pi_v * 0.25f * Size[0] * Size[0] * Len( Sub( St[1], St[0] ) ); }
                else if( P.m_Shape == "cyl" )
                {
                    const float Top = ArgNumber( "top", 1, 0, 100 ), Hole = ArgNumber( "hole", 0, 0, 0.98f ), Sweep = ArgNumber( "sweep", 360, 1, 360 );
                    Volume = Disc * Size[1] * ( ( 1 + Top + Top * Top ) / 3 - Hole * Hole ) * Sweep / 360;
                    if( isRoundXZ && Top > 0.9f && Sweep > 359.9f ) Round = 1;
                }
                else if( P.m_Shape == "plate" ) Volume = std::max( 1e-9f, PlateArea * Size[2] );
                else if( P.m_Shape == "sphere" ) { Volume = Disc * Size[1] * 2 / 3; if( isRoundXZ && std::abs( Size[0] - Size[1] ) <= 0.02f * Size[0] ) Round = 2; }
                else if( P.m_Shape == "ring" )   { Volume = pi_v * 0.25f * Size[1] * Size[1] * pi_v * ( 0.5f * ( Size[0] + Size[2] ) - Size[1] ); if( isRoundXZ ) Round = 1; }
                else if( P.m_Shape == "lathe" )
                {
                    // A turned shape whose side stays within a tenth of its width is a cylinder for collision (a drum, a column)
                    float Narrow = 1; Volume = 0;
                    for( auto& Co : Mesh.m_Corners ) { const float r = std::sqrt( Co.m_Pos[0] * Co.m_Pos[0] + Co.m_Pos[2] * Co.m_Pos[2] ) / std::max( 1e-6f, Size[0] * 0.5f ); if( r > 0.02f ) Narrow = std::min( Narrow, r ); }
                    Volume = Disc * Size[1] * Narrow * Narrow;
                    if( isRoundXZ && Narrow >= 0.9f ) Round = 1;
                }
                else if( P.m_Shape == "wedge" ) Volume *= 0.5f * ( 1 + ArgNumber( "top", 0, 0, 1 ) );
            }

            // The copies. Each is: where its centre is, how it is turned, and which sides it is mirrored on.
            if( !isTube ) { EndA = { 0, -Size[1] * 0.5f, 0 }; EndB = { 0, Size[1] * 0.5f, 0 }; }
            struct copy { vec3 m_Pos; float m_TurnY; std::array<bool, 3> m_Flip; vec3 m_Rot; };
            std::vector<copy> Copies{ { Pos, 0, { false, false, false }, Rot } };
            int nRepeats = 0;
            for( auto& R : S.m_Repeats ) if( R.m_Part == P.m_Name )
            {
                if( ++nRepeats > 1 ) { Bad( std::format( "{}: it has two lines in the Repeat record; one is the most", Where ) ); Ok = false; break; }
                float Count = 1, TurnDeg = 0; vec3 Step = {};
                const bool Good = Number( R.m_Count, Count, Where + ", Repeat Count" ) & Three( R.m_Step, Step, Where + ", Repeat Step" ) & Number( R.m_Turn, TurnDeg, Where + ", Repeat Turn" );
                if( !Good ) { Ok = false; continue; }
                if( std::abs( Count - std::round( Count ) ) > 1e-3f || Count < 1 || Count > 1000 ) { Bad( std::format( "{}: Repeat Count \"{}\" is {}; it must be a whole number, 1 to 1000 (floor(...) and round(...) make one)", Where, R.m_Count, Count ) ); Ok = false; continue; }
                Copies.clear();
                for( int i = 0; i < int( std::round( Count ) ); ++i )
                {
                    vec3 PosI = Pos, RotI = Rot;
                    if( i > 0 && !PosRot( i, PosI, RotI ) ) { Ok = false; break; }
                    vec3 C = Add( PosI, Mul( Step, float(i) ) );
                    C = Turn( C, { 0, TurnDeg * i, 0 } );
                    Copies.push_back( { C, TurnDeg * i, { false, false, false }, RotI } );
                }
            }
            for( auto& W : Words( P.m_Mirror ) )
            {
                const int a = W == "x" ? 0 : W == "y" ? 1 : W == "z" ? 2 : -1;
                if( a < 0 ) { Bad( std::format( "{}: Mirror '{}' is not x, y or z", Where, W ) ); Ok = false; continue; }
                const auto n = Copies.size();
                for( std::size_t i = 0; i < n; ++i ) { copy C = Copies[i]; C.m_Flip[a] = !C.m_Flip[a]; Copies.push_back( C ); }
            }
            if( !Ok ) continue;

            const std::size_t nAll = Copies.size() * GCopies.size();
            for( std::size_t iCopy = 0; iCopy < Copies.size(); ++iCopy )
            {
                const auto& C = Copies[iCopy];
                const auto& G = GCopies[iPass];
                const std::size_t i = nNamed++;
                solid So;
                So.m_Name       = nAll == 1 ? P.m_Name : std::format( "{}.{}", P.m_Name, i );
                So.m_iPart      = int(iPart);
                So.m_iMaterial  = iMaterial;
                for( auto& F : S.m_Finishes ) if( F.m_Material == P.m_Material ) So.m_bSeeThrough = F.m_Opacity < 1.0f;
                const hinge_at* pHinge = HingeOf.count( P.m_Name ) ? &M.m_Hinges[HingeOf[P.m_Name]] : nullptr;
                vec3 HingeDeg = { 0, 0, 0 }; if( pHinge ) HingeDeg[pHinge->m_Axis] = pHinge->m_Angle;
                So.m_iHinge     = pHinge ? HingeOf[P.m_Name] : -1;
                float UseTurns = 0; for( int u = P.m_iUse; u >= 0 && u < int( S.m_Used.size() ); u = S.m_Used[std::size_t( u )].m_iOuter ) UseTurns += UseTurn[std::size_t( u )];
                const bool isTurned = C.m_Rot[0] != 0 || C.m_Rot[1] != 0 || C.m_Rot[2] != 0 || std::fmod( std::abs( C.m_TurnY + G.m_Turn + UseTurns ), 180.0f ) != 0 || ( pHinge && std::fmod( std::abs( pHinge->m_Angle ), 180.0f ) != 0 );
                So.m_isPlainBox = P.m_Shape == "box" && !isTurned;
                So.m_isBox      = P.m_Shape == "box";
                So.m_Round = Round; So.m_Collide = int( Collide ); So.m_Grain = int( Grain ); So.m_Volume = Volume;
                const int nFlips = int(C.m_Flip[0]) + int(C.m_Flip[1]) + int(C.m_Flip[2]);

                // A point of the shape -> where it is in the model: turned, turned with its copy, put in place, mirrored
                auto Place = [&]( vec3 V, bool isDirection )
                {
                    V = details::Turn( V, C.m_Rot );
                    V = details::Turn( V, { 0, C.m_TurnY, 0 } );
                    if( !isDirection ) V = Add( V, C.m_Pos );
                    for( int a = 0; a < 3; ++a ) if( C.m_Flip[a] ) V[a] = -V[a];
                    if( pHinge ) V = isDirection ? details::Turn( V, HingeDeg ) : Add( pHinge->m_At, details::Turn( Sub( V, pHinge->m_At ), HingeDeg ) );      // it hangs on a hinge: turned round the hinge's line
                    if( !isDirection ) V = Add( V, G.m_Off );
                    V = details::Turn( V, { 0, G.m_Turn, 0 } );
                    // a part out of a used file: turned and placed with that file, from the innermost use outwards
                    for( int u = P.m_iUse; u >= 0 && u < int( S.m_Used.size() ); u = S.m_Used[std::size_t( u )].m_iOuter )
                    {
                        V = details::Turn( V, { 0, UseTurn[std::size_t( u )], 0 } );
                        if( !isDirection ) V = Add( V, UsePos[std::size_t( u )] );
                    }
                    return V;
                };
                So.m_Corners.reserve( Mesh.m_Corners.size() );
                for( auto& Co : Mesh.m_Corners ) So.m_Corners.push_back( { Place( Co.m_Pos, false ), Place( Co.m_Normal, true ), Co.m_isWrapped, Co.m_U, Co.m_V } );
                for( auto& T : Mesh.m_Triangles ) So.m_Triangles.push_back( ( nFlips & 1 ) ? std::array<std::int32_t, 3>{ T[0], T[2], T[1] } : T );
                So.m_EndA = Place( EndA, false ); So.m_EndB = Place( EndB, false );
                So.m_Box = { So.m_Corners[0].m_Pos, So.m_Corners[0].m_Pos };
                for( auto& Co : So.m_Corners ) So.m_Box.Add( Co.m_Pos );
                if( Mesh.m_Stretches.empty() )
                {
                    So.m_Pieces.push_back( So.m_Box );
                    // The box round the part as it was made, turned and placed with it
                    So.m_Boxes.push_back( { Place( { 0, 0, 0 }, false ), { Place( { 1, 0, 0 }, true ), Place( { 0, 1, 0 }, true ), Place( { 0, 0, 1 }, true ) }, Mul( Size, 0.5f ) } );
                }
                else for( auto& St : Mesh.m_Stretches )
                {
                    const vec3 A = Place( St[0], false ), B = Place( St[1], false ); const float r = Size[0] * 0.5f;
                    box Bx{ A, A }; Bx.Add( B );
                    for( int a = 0; a < 3; ++a ) { Bx.m_Min[a] -= r; Bx.m_Max[a] += r; }
                    So.m_Pieces.push_back( Bx );
                    // A stretch: a box along it, as thick as the tube and reaching half a thickness past each end, as before
                    const vec3 Along = Norm( Sub( B, A ) ); const vec3 Side = Norm( Cross( Along, std::abs( Along[1] ) < 0.9f ? vec3{ 0, 1, 0 } : vec3{ 1, 0, 0 } ) );
                    So.m_Boxes.push_back( { Mul( Add( A, B ), 0.5f ), { Along, Side, Cross( Along, Side ) }, { Len( Sub( B, A ) ) * 0.5f + r, r, r } } );
                }
                if( isCutter ) { M.m_Cutters.push_back( std::move( So ) ); continue; }
                solid Lf;
                if( !LeafMesh.m_Corners.empty() )
                {   // the leaves go where the tree goes: same place, same box for touching; never a collision shape
                    Lf.m_Name = So.m_Name + ".leaves"; Lf.m_iPart = So.m_iPart; Lf.m_iMaterial = iLeafMaterial; Lf.m_iHinge = So.m_iHinge;
                    Lf.m_Collide = 0; Lf.m_Grain = 0; Lf.m_Volume = 1e-6f; Lf.m_bSeeThrough = true;
                    for( auto& Co : LeafMesh.m_Corners ) Lf.m_Corners.push_back( { Place( Co.m_Pos, false ), Place( Co.m_Normal, true ), Co.m_isWrapped, Co.m_U, Co.m_V } );
                    for( auto& T : LeafMesh.m_Triangles ) Lf.m_Triangles.push_back( ( nFlips & 1 ) ? std::array<std::int32_t, 3>{ T[0], T[2], T[1] } : T );
                    Lf.m_EndA = So.m_EndA; Lf.m_EndB = So.m_EndB; Lf.m_Pieces = So.m_Pieces; Lf.m_Boxes = So.m_Boxes;
                    Lf.m_Box = So.m_Box; for( auto& Co : Lf.m_Corners ) Lf.m_Box.Add( Co.m_Pos );     // (the wood's box and the cards': the leaves stand where their tree stands)
                }
                ByPart[P.m_Name].push_back( int(M.m_Solids.size()) );
                M.m_Solids.push_back( std::move( So ) );
                if( !Lf.m_Corners.empty() ) { ByPart[P.m_Name].push_back( int(M.m_Solids.size()) ); M.m_Solids.push_back( std::move( Lf ) ); }
            }
        }
        Values.erase( "k" );
        if( S.m_Parts.empty() ) Bad( "the model has no parts" );
        else if( M.m_Solids.empty() && M.m_Errors.empty() ) Bad( M.m_Cutters.empty() ? "every part is switched off, so the model is empty" : "every part that is there takes away (Arg cuts), so the model is empty" );

        // Too big to go on with: said before the cuts, which look at every triangle
        {
            std::size_t n = 0; for( auto& So : M.m_Solids ) n += So.m_Triangles.size(); for( auto& So : M.m_Cutters ) n += So.m_Triangles.size();
            if( n > WorkLimits().m_Triangles ) { Bad( std::format( "the model has {} triangles before its cuts; more than {} is not checked. Fewer copies (Repeat, Group) or fewer sides", n, WorkLimits().m_Triangles ) ); return M; }
        }

        // The cuts. Every copy of a cutter is taken out of every copy of each part its Arg cuts names, in the order of the file.
        if( M.m_Errors.empty() && !M.m_Cutters.empty() )
        {
            std::set<std::string> CutterNames; for( auto& C : M.m_Cutters ) CutterNames.insert( S.m_Parts[std::size_t( C.m_iPart )].m_Name );
            for( auto& A : S.m_Args ) if( A.m_Name == "cuts" ) CutterNames.insert( A.m_Part );     // also one that is switched off
            std::set<int> Looked;       // the targets already known to be closed
            for( std::size_t iPart = 0; iPart < S.m_Parts.size(); ++iPart )
            {
                const auto& P = S.m_Parts[iPart];
                std::vector<const solid*> Mine; for( auto& C : M.m_Cutters ) if( C.m_iPart == int( iPart ) ) Mine.push_back( &C );
                if( Mine.empty() ) continue;
                const std::string Where = std::format( "part '{}'", P.m_Name );
                std::string List; for( auto& A : S.m_Args ) if( A.m_Part == P.m_Name && A.m_Name == "cuts" ) List = A.m_Value;
                const auto Targets = Words( List );
                if( Targets.empty() ) { Bad( std::format( "{}: Arg cuts names no part; it is the list of the parts this one is taken out of", Where ) ); continue; }
                for( auto& Name : Targets )
                {
                    if( Name == P.m_Name ) { Bad( std::format( "{}: Arg cuts names the part itself", Where ) ); continue; }
                    if( !PartIndex.count( Name ) ) { Bad( std::format( "{}: Arg cuts names '{}', which is not a part", Where, Name ) ); continue; }
                    if( CutterNames.count( Name ) ) { Bad( std::format( "{}: Arg cuts names '{}', which takes away itself; a cut is made in a part that is there", Where, Name ) ); continue; }
                    bool Any = false, Stop = false;
                    for( int iSolid : ByPart[Name] )
                    {
                        if( Stop ) break;
                        solid& T = M.m_Solids[std::size_t( iSolid )];
                        if( T.m_iHinge != Mine[0]->m_iHinge ) { Bad( std::format( "{} cuts '{}', and only one of the two hangs on a hinge (or each on another): the hole would stay behind when the part turns. Name both in the same Hinge", Where, Name ) ); Stop = true; break; }
                        if( Looked.insert( iSolid ).second && OpenSides( T ) != 0 ) { Bad( std::format( "part '{}' is not a closed shape (a lathe that is open, or turned less than all the way round), so nothing can be cut out of it", T.m_Name ) ); Stop = true; break; }
                        for( auto pC : Mine )
                        {
                            const cut_report R = Cut( T, *pC );
                            if( R.m_bStopped )
                            {
                                if( !Work.m_bSaid ) Bad( std::format( "{}: taking it out of '{}' is more work than one check may take (over {:.0f} seconds, or millions of pieces). Make it less: fewer copies of the cutter, fewer cuts in the same part, or fewer sides on what is round", Where, T.m_Name, WorkLimits().m_Seconds ) );
                                Work.m_bSaid = true; Stop = true; break;
                            }
                            if( R.m_bAllGone ) { Bad( std::format( "{} takes all of '{}' away: nothing of it is left", Where, T.m_Name ) ); Stop = true; break; }
                            if( R.m_bTookAway ) { Any = true; if( T.m_Round != 3 ) { CutBoxes( T, *pC ); T.m_Round = 0; } T.m_Volume = MeshVolume( T ); }
                            else if( R.m_bNewFaces ) { Any = true; M.m_Remarks.push_back( std::format( "{} makes a hollow inside '{}' that nobody can see", Where, T.m_Name ) ); }
                        }
                    }
                    if( !Any && !Stop && !ByPart[Name].empty() ) M.m_Warnings.push_back( std::format( "{} takes nothing away from '{}': the two do not reach into each other", Where, Name ) );
                }
            }
        }
        if( !M.m_Errors.empty() ) return M;

        M.m_Box = M.m_Solids[0].m_Box;
        for( auto& So : M.m_Solids ) { M.m_Box.Add( So.m_Box.m_Min ); M.m_Box.Add( So.m_Box.m_Max ); M.m_nTriangles += So.m_Triangles.size(); }

        // Touching is judged on the boxes round the parts, turned with them (so a leaning part must really reach its neighbour)
        auto Touch = []( const solid& A, const solid& B ) { for( auto& a : A.m_Boxes ) for( auto& b : B.m_Boxes ) if( a.Touches( b, touch_tolerance_v ) ) return true; return false; };
        auto OnFloor = []( const solid& A ) { return std::abs( A.m_Box.m_Min[1] ) <= touch_tolerance_v; };

        // Check 1: the On statements
        for( auto& So : M.m_Solids )
        {
            for( auto& W : details::Words( S.m_Parts[So.m_iPart].m_On ) )
            {
                if( W == "floor" )
                {
                    if( !OnFloor( So ) ) Bad( std::format( "part '{}' must be on the floor, but its underside is at {:.3f} m", So.m_Name, So.m_Box.m_Min[1] ) );
                    continue;
                }
                // "name" one copy of it is enough; "all:name" every copy of it; "same:name" the copy with this copy's own number; "name.2" that one copy
                std::string Name = W; int Mode = 0;
                if( W.rfind( "all:", 0 ) == 0 )  { Name = W.substr( 4 ); Mode = 1; }
                if( W.rfind( "same:", 0 ) == 0 ) { Name = W.substr( 5 ); Mode = 2; }
                if( std::any_of( M.m_Cutters.begin(), M.m_Cutters.end(), [&]( auto& C ){ return S.m_Parts[std::size_t( C.m_iPart )].m_Name == Name; } ) ) { Bad( std::format( "part '{}': On names '{}', which takes away (Arg cuts): nothing can stand on it", So.m_Name, Name ) ); continue; }
                auto It = ByPart.find( Name );
                if( It == ByPart.end() && Mode == 0 )
                {
                    // one named copy: "leg.2"
                    int iOne = -1;
                    for( std::size_t i = 0; i < M.m_Solids.size(); ++i ) if( M.m_Solids[i].m_Name == W ) iOne = int(i);
                    if( iOne < 0 ) { Bad( std::format( "part '{}': On names '{}', which is not a part and not a copy of one", So.m_Name, W ) ); continue; }
                    if( !Touch( So, M.m_Solids[iOne] ) ) Bad( std::format( "part '{}' must touch '{}', but it does not", So.m_Name, W ) );
                    continue;
                }
                if( It == ByPart.end() ) { Bad( std::format( "part '{}': On names '{}', which is not a part", So.m_Name, Name ) ); continue; }
                if( Mode == 0 )
                {
                    bool Any = false;
                    for( int i : It->second ) Any = Any || Touch( So, M.m_Solids[i] );
                    if( !Any ) Bad( std::format( "part '{}' must touch '{}', but it does not", So.m_Name, Name ) );
                }
                else if( Mode == 1 )
                {
                    if( It->second.empty() ) Bad( std::format( "part '{}' must touch every '{}', but there is none", So.m_Name, Name ) );
                    for( int i : It->second ) if( !Touch( So, M.m_Solids[i] ) ) { Bad( std::format( "part '{}' must touch every '{}', but it does not touch '{}'", So.m_Name, Name, M.m_Solids[i].m_Name ) ); break; }
                }
                else
                {
                    const auto& Mine = ByPart[S.m_Parts[So.m_iPart].m_Name];
                    const auto  iAt  = std::size_t( std::find( Mine.begin(), Mine.end(), int( &So - M.m_Solids.data() ) ) - Mine.begin() );
                    if( Mine.size() != It->second.size() ) Bad( std::format( "part '{}': On says same:{}, but there are {} copies of '{}' and {} of '{}'", So.m_Name, Name, Mine.size(), S.m_Parts[So.m_iPart].m_Name, It->second.size(), Name ) );
                    else if( !Touch( So, M.m_Solids[It->second[iAt]] ) ) Bad( std::format( "part '{}' must touch '{}', the copy with its own number, but it does not", So.m_Name, M.m_Solids[It->second[iAt]].m_Name ) );
                }
            }
        }

        // Check 2: nothing floats. A part stands when it touches the floor, or touches a part that stands.
        {
            std::vector<char> Stands( M.m_Solids.size(), 0 );
            for( std::size_t i = 0; i < M.m_Solids.size(); ++i ) Stands[i] = OnFloor( M.m_Solids[i] );
            for( bool Changed = true; Changed; )
            {
                Changed = false;
                for( std::size_t i = 0; i < M.m_Solids.size(); ++i ) if( !Stands[i] )
                    for( std::size_t j = 0; j < M.m_Solids.size(); ++j ) if( Stands[j] && Touch( M.m_Solids[i], M.m_Solids[j] ) ) { Stands[i] = 1; Changed = true; break; }
            }
            for( std::size_t i = 0; i < M.m_Solids.size(); ++i ) if( !Stands[i] )
                Bad( std::format( "part '{}' floats: it touches nothing that reaches the floor (its underside is at {:.3f} m)", M.m_Solids[i].m_Name, M.m_Solids[i].m_Box.m_Min[1] ) );
            if( M.m_Box.m_Min[1] < -touch_tolerance_v ) Bad( std::format( "the model goes {:.3f} m below the floor (Y = 0)", -M.m_Box.m_Min[1] ) );
        }

        // Check 3: a part hidden inside a box, also a box that is turned: every corner of the part lies in it.
        // Only a solid box hides: what is inside glass is seen (a handle in a glass case).
        // A remark, not a mistake: it may be meant (a copy made a moment ago and not yet moved, something for an opened door to show),
        // so the model is made. Whoever writes a file, a person or an AI, is still told.
        {
            auto In = []( const solid& A, const solid& B ) { for( auto& Co : A.m_Corners ) if( !B.m_Boxes[0].Holds( Co.m_Pos, touch_tolerance_v ) ) return false; return true; };
            for( std::size_t i = 0; i < M.m_Solids.size(); ++i ) for( std::size_t j = 0; j < M.m_Solids.size(); ++j )
                if( i != j && M.m_Solids[j].m_isBox && !M.m_Solids[j].m_bSeeThrough && In( M.m_Solids[i], M.m_Solids[j] ) && !( M.m_Solids[i].m_isBox && In( M.m_Solids[j], M.m_Solids[i] ) && i < j ) )
                    M.m_Remarks.push_back( std::format( "part '{}' is hidden inside '{}': nobody can see it", M.m_Solids[i].m_Name, M.m_Solids[j].m_Name ) );
        }

        // Check 4: the promised size and the triangle budget
        vec3 Promised = {};
        if( Three( S.m_Size, Promised, "the Parts record, Size" ) ) for( int a = 0; a < 3; ++a )
        {
            const float Is = M.m_Box.m_Max[a] - M.m_Box.m_Min[a];
            if( Promised[a] > 0 && std::abs( Is - Promised[a] ) > size_tolerance_v )
                Bad( std::format( "the whole measures {:.3f} m along {}, but the file promises {:.3f} m", Is, axis_v[a], Promised[a] ) );
        }
        if( S.m_Triangles > 0 && M.m_nTriangles > std::size_t( S.m_Triangles ) )
            Bad( std::format( "the model has {} triangles, more than its budget of {} (fewer sides on round parts is the cheapest saving)", M.m_nTriangles, S.m_Triangles ) );
        return M;
    }
}

//--------------------------------------------------------------------------------------------------
// The two parts that need the other libraries: reading the file (xtextfile) and making the mesh (xraw3d)
//--------------------------------------------------------------------------------------------------
#ifdef TEXTFILE_H
namespace xparts
{
    // -> "" or what is wrong with the file
    inline std::string LoadOne( source& S, std::wstring_view FileName );
    namespace details
    {
        inline std::string LoadWithUses( source& S, const std::filesystem::path& File, std::vector<std::filesystem::path>& Way )
        {
            if( auto Err = LoadOne( S, File.wstring() ); !Err.empty() ) return Err;
            Way.push_back( File );
            auto Err = ExpandUses( S, [&]( const std::string& Name, source& C ) -> std::string
            {
                std::error_code Ec;
                const auto Full = ( File.parent_path() / std::filesystem::path( Name ) ).lexically_normal();
                if( !std::filesystem::exists( Full, Ec ) ) return std::format( "which is not there (looked for {})", Full.string() );
                for( auto& W : Way ) if( std::filesystem::equivalent( W, Full, Ec ) )
                {
                    std::string Chain; for( auto& X : Way ) Chain += X.filename().string() + " uses ";
                    return std::format( "and that goes round in a circle: {}{}", Chain, Full.filename().string() );
                }
                if( auto E = LoadWithUses( C, Full, Way ); !E.empty() ) return std::format( "which cannot be used: {}", E );
                for( auto& F : C.m_Files ) F = ( std::filesystem::path( Name ).parent_path() / F ).lexically_normal().generic_string();     // as seen from this file's folder
                return {};
            } );
            Way.pop_back();
            return Err;
        }
    }
    // -> "" or what is wrong with the file. The files it uses (shape "use") are read from its folder and put in (ExpandUses).
    inline std::string Load( source& S, std::wstring_view FileName )
    {
        std::vector<std::filesystem::path> Way;
        return details::LoadWithUses( S, std::filesystem::path( FileName ), Way );
    }
    // One file alone, as it is written: a part of shape "use" stays one part
    inline std::string LoadOne( source& S, std::wstring_view FileName )
    {
        S = {};
        xtextfile::stream File;
        const auto Text = []( xerr& Err ) { std::string M( Err.getMessage() ); Err.clear(); return M; };
        if( auto Err = File.Open( true, FileName, xtextfile::file_type::TEXT ); Err ) return Text( Err );
        auto T3 = [&]<std::size_t N>( const char (&Name)[N], text3& T ) { return File.Field( Name, T[0], T[1], T[2] ); };

        if( auto Err = File.Record( "Parts", [&]( std::size_t&, xerr& ){}, [&]( std::size_t, xerr& Err )
            {
                   (Err = File.Field( "Name",      S.m_Name      ))
                || (Err = File.Field( "Version",   S.m_Version   ))
                || (Err = T3(         "Size",      S.m_Size      ))
                || (Err = File.Field( "Triangles", S.m_Triangles ))
                ;
            }); Err ) return "the Parts record: " + Text( Err );
        if( S.m_Version < 1 || S.m_Version > 5 ) return std::format( "the Parts record: Version {} is not one this code reads (1 to 5)", S.m_Version );

        bool bNoSize = false;
        bool bNoStep = false;       // version 2 added the Step column to Param; a version 1 file has none and every value is allowed
        if( auto Err = File.Record( "Param", [&]( std::size_t& C, xerr& ){ S.m_Params.resize( C ); }, [&]( std::size_t I, xerr& Err )
            {
                auto& P = S.m_Params[I];
                   (Err = File.Field( "Name",  P.m_Name  ))
                || (Err = File.Field( "Value", P.m_Value ))
                || (Err = File.Field( "Min",   P.m_Min   ))
                || (Err = File.Field( "Max",   P.m_Max   ))
                || (Err = File.Field( "Help",  P.m_Help  ))
                ;
                if( !Err && S.m_Version >= 2 ) { if( auto E = File.Field( "Step", P.m_Step ); E ) { E.clear(); bNoStep = true; } }      // version 2 added the column; a version 1 file has none and every value is allowed
            }); Err ) return "the Param record: " + Text( Err );
        if( bNoStep ) return "the Param record: a version 2 file has a Step:f column after Max (0 = any value, 1 = whole steps from Min); this one has none";

        if( File.getRecordName() == "Value" )
        if( auto Err = File.Record( "Value", [&]( std::size_t& C, xerr& ){ S.m_Values.resize( C ); }, [&]( std::size_t I, xerr& Err )
            {
                   (Err = File.Field( "Name",    S.m_Values[I].m_Name    ))
                || (Err = File.Field( "Formula", S.m_Values[I].m_Formula ))
                ;
            }); Err ) return "the Value record: " + Text( Err );

        bool bNoGrain = false;
        if( auto Err = File.Record( "Material", [&]( std::size_t& C, xerr& ){ S.m_Materials.resize( C ); }, [&]( std::size_t I, xerr& Err )
            {
                   (Err = File.Field( "Name", S.m_Materials[I].m_Name ))
                || (Err = File.Field( "Path", S.m_Materials[I].m_Path ))
                ;
                // Version 3 added Size: the metres one repeat of the material's texture covers. Before it, always one metre.
                if( !Err && S.m_Version >= 3 ) { if( auto E = File.Field( "Size", S.m_Materials[I].m_Size ); E ) { E.clear(); bNoSize = true; } }
                // Version 5 added Grain: 1 for a material whose texture has a grain (wood), 0 for one that has none (stone, metal)
                if( !Err && !bNoSize && S.m_Version >= 5 ) { if( auto E = File.Field( "Grain", S.m_Materials[I].m_Grain ); E ) { E.clear(); bNoGrain = true; } }
            }); Err ) return "the Material record: " + Text( Err );
        if( bNoGrain ) return "the Material record: a version 5 file has a Grain column (Grain:d, 1 for a material with a grain like wood, 0 for one without); this one has none";
        for( auto& Ma : S.m_Materials ) if( Ma.m_Grain != 0 && Ma.m_Grain != 1 ) return std::format( "the Material record: '{}' has Grain {}; it is 1 (the texture has a grain, it runs along each part) or 0 (it has none)", Ma.m_Name, Ma.m_Grain );
        if( bNoSize ) return "the Material record: a version 3 file has a Size column (Size:f, the metres one repeat of the texture covers); this one has none";
        for( auto& Ma : S.m_Materials ) if( !( Ma.m_Size > 0 ) || !std::isfinite( Ma.m_Size ) ) return std::format( "the Material record: '{}' has Size {}; it is the metres one repeat of its texture covers, more than 0", Ma.m_Name, Ma.m_Size );

        bool bNoGlow = false;
        if( File.getRecordName() == "Finish" )
        if( auto Err = File.Record( "Finish", [&]( std::size_t& C, xerr& ){ S.m_Finishes.resize( C ); }, [&]( std::size_t I, xerr& Err )
            {
                auto& F = S.m_Finishes[I];
                   (Err = File.Field( "Material", F.m_Material ))
                || (Err = File.Field( "Color",    F.m_R, F.m_G, F.m_B ))
                || (Err = File.Field( "Rough",    F.m_Rough ))
                || (Err = File.Field( "Metal",    F.m_Metal ))
                ;
                // Version 4 added Glow and Opacity. Before it: nothing glows and nothing is see-through.
                if( !Err && S.m_Version >= 4 ) { if( auto E = File.Field( "Glow", F.m_Glow ); E ) { E.clear(); bNoGlow = true; } else if( auto E2 = File.Field( "Opacity", F.m_Opacity ); E2 ) { E2.clear(); bNoGlow = true; } }
            }); Err ) return "the Finish record: " + Text( Err );
        if( bNoGlow ) return "the Finish record: a version 4 file has the columns Glow:f (0 not lit, above 0 lit by itself) and Opacity:f (1 solid, below 1 see-through) after Metal; this one has not";

        if( File.getRecordName() == "Profile" )
        if( auto Err = File.Record( "Profile", [&]( std::size_t& C, xerr& ){ S.m_Profiles.resize( C ); }, [&]( std::size_t I, xerr& Err )
            {
                   (Err = File.Field( "Name", S.m_Profiles[I].m_Name ))
                || (Err = File.Field( "R",    S.m_Profiles[I].m_R    ))
                || (Err = File.Field( "Y",    S.m_Profiles[I].m_Y    ))
                ;
            }); Err ) return "the Profile record: " + Text( Err );

        if( File.getRecordName() == "Path" )
        if( auto Err = File.Record( "Path", [&]( std::size_t& C, xerr& ){ S.m_Paths.resize( C ); }, [&]( std::size_t I, xerr& Err )
            {
                   (Err = File.Field( "Name",  S.m_Paths[I].m_Name  ))
                || (Err = T3(         "Point", S.m_Paths[I].m_Point ))
                ;
            }); Err ) return "the Path record: " + Text( Err );

        if( auto Err = File.Record( "Part", [&]( std::size_t& C, xerr& ){ S.m_Parts.resize( C ); }, [&]( std::size_t I, xerr& Err )
            {
                auto& P = S.m_Parts[I];
                   (Err = File.Field( "Name",     P.m_Name     ))
                || (Err = File.Field( "Shape",    P.m_Shape    ))
                || (Err = T3(         "Size",     P.m_Size     ))
                || (Err = T3(         "Pos",      P.m_Pos      ))
                || (Err = T3(         "Rot",      P.m_Rot      ))
                || (Err = File.Field( "Mirror",   P.m_Mirror   ))
                || (Err = File.Field( "On",       P.m_On       ))
                || (Err = File.Field( "Material", P.m_Material ))
                ;
            }); Err ) return "the Part record: " + Text( Err );

        if( File.getRecordName() == "Arg" )
        if( auto Err = File.Record( "Arg", [&]( std::size_t& C, xerr& ){ S.m_Args.resize( C ); }, [&]( std::size_t I, xerr& Err )
            {
                   (Err = File.Field( "Part",  S.m_Args[I].m_Part  ))
                || (Err = File.Field( "Name",  S.m_Args[I].m_Name  ))
                || (Err = File.Field( "Value", S.m_Args[I].m_Value ))
                ;
            }); Err ) return "the Arg record: " + Text( Err );

        if( File.getRecordName() == "Repeat" )
        if( auto Err = File.Record( "Repeat", [&]( std::size_t& C, xerr& ){ S.m_Repeats.resize( C ); }, [&]( std::size_t I, xerr& Err )
            {
                   (Err = File.Field( "Part",  S.m_Repeats[I].m_Part  ))
                || (Err = File.Field( "Count", S.m_Repeats[I].m_Count ))
                || (Err = T3(         "Step",  S.m_Repeats[I].m_Step  ))
                || (Err = File.Field( "Turn",  S.m_Repeats[I].m_Turn  ))
                ;
            }); Err ) return "the Repeat record: " + Text( Err );
        if( File.getRecordName() == "Hinge" )
        if( auto Err = File.Record( "Hinge", [&]( std::size_t& C, xerr& ){ S.m_Hinges.resize( C ); }, [&]( std::size_t I, xerr& Err )
            {
                   (Err = File.Field( "Name",  S.m_Hinges[I].m_Name  ))
                || (Err = File.Field( "Parts", S.m_Hinges[I].m_Parts ))
                || (Err = T3(         "At",    S.m_Hinges[I].m_At    ))
                || (Err = File.Field( "Axis",  S.m_Hinges[I].m_Axis  ))
                || (Err = File.Field( "Angle", S.m_Hinges[I].m_Angle ))
                || (Err = File.Field( "Min",   S.m_Hinges[I].m_Min   ))
                || (Err = File.Field( "Max",   S.m_Hinges[I].m_Max   ));
            }); Err ) return "the Hinge record: " + Text( Err );
        if( File.getRecordName() == "Light" )
        if( auto Err = File.Record( "Light", [&]( std::size_t& C, xerr& ){ S.m_Lights.resize( C ); }, [&]( std::size_t I, xerr& Err )
            {
                   (Err = File.Field( "Name",      S.m_Lights[I].m_Name      ))
                || (Err = File.Field( "On",        S.m_Lights[I].m_On        ))
                || (Err = T3(         "At",        S.m_Lights[I].m_At        ))
                || (Err = T3(         "Color",     S.m_Lights[I].m_Color     ))
                || (Err = File.Field( "Intensity", S.m_Lights[I].m_Intensity ))
                || (Err = File.Field( "Radius",    S.m_Lights[I].m_Radius    ));
            }); Err ) return "the Light record: " + Text( Err );
        if( File.getRecordName() == "Group" )
        if( auto Err = File.Record( "Group", [&]( std::size_t& C, xerr& ){ S.m_Groups.resize( C ); }, [&]( std::size_t I, xerr& Err )
            {
                   (Err = File.Field( "Name",  S.m_Groups[I].m_Name  ))
                || (Err = File.Field( "Parts", S.m_Groups[I].m_Parts ))
                || (Err = T3(         "Pos",   S.m_Groups[I].m_Pos   ))
                || (Err = File.Field( "Count", S.m_Groups[I].m_Count ))
                || (Err = T3(         "Step",  S.m_Groups[I].m_Step  ))
                || (Err = File.Field( "Turn",  S.m_Groups[I].m_Turn  ));
            }); Err ) return "the Group record: " + Text( Err );
        // A record that is still waiting here stands in the wrong place: everything above passed it by, and the parts that needed it
        // would be blamed for what is in fact there (a tube "without a path" whose Path record came after Part).
        if( !File.isEOF() )
        {
            const std::string Left( File.getRecordName() );
            static const char* const order_v[] = { "Parts", "Param", "Value", "Material", "Finish", "Profile", "Path", "Part", "Arg", "Repeat", "Hinge", "Light", "Group" };
            int iLeft = -1; for( int i = 0; i < 13; ++i ) if( Left == order_v[i] ) iLeft = i;
            if( iLeft < 0 ) return std::format( "the record '{}' is not one this format has (Parts, Param, Value, Material, Finish, Profile, Path, Part, Arg, Repeat, Hinge, Light, Group)", Left );
            return std::format( "the {} record stands in the wrong place, or is there twice: it comes {}. The order is Parts, Param, Value, Material, Finish, Profile, Path, Part, Arg, Repeat, Hinge, Light, Group", Left, iLeft + 1 < 13 ? std::format( "before {}", order_v[iLeft + 1] ) : std::string( "last" ) );
        }
        return {};
    }
}
#endif

//--------------------------------------------------------------------------------------------------
// For an editor: where a part is written in the file, and which parameters reach it
//--------------------------------------------------------------------------------------------------
namespace xparts
{
    struct part_line { int m_Line = 0; std::string m_Text; };       // m_Line counts from 1; 0: not found

    // The line of each part in the file's text, in the Part record's order (as source::m_Parts)
    inline std::vector<part_line> PartLines( std::string_view Text )
    {
        std::vector<part_line> Out;
        int  Line = 0, Left = -1;       // Left: data lines of the Part record still to come (-1: not in it yet, -2: its header line is next)
        for( std::size_t i = 0; i < Text.size() && Left != 0; )
        {
            const auto e = std::min( Text.find( '\n', i ), Text.size() );
            std::string_view L = Text.substr( i, e - i ); i = e + 1; ++Line;
            while( !L.empty() && ( L.back() == '\r' || L.back() == ' ' || L.back() == '\t' ) ) L.remove_suffix( 1 );
            std::string_view T = L; while( !T.empty() && ( T.front() == ' ' || T.front() == '\t' ) ) T.remove_prefix( 1 );
            if( T.empty() || T.starts_with( "//" ) ) continue;
            if( Left == -1 )
            {
                if( T.front() != '[' ) continue;
                auto H = T.substr( 1 ); while( !H.empty() && H.front() == ' ' ) H.remove_prefix( 1 );
                if( !H.starts_with( "Part" ) || H.size() < 5 || ( H[4] != ' ' && H[4] != ':' ) ) continue;
                const auto c = H.find( ':' ); if( c == std::string_view::npos ) continue;
                Left = -2; Out.resize( std::size_t( std::max( 0, std::atoi( std::string( H.substr( c + 1 ) ).c_str() ) ) ) );
                if( Out.empty() ) break;
            }
            else if( Left == -2 ) { if( T.front() == '{' ) Left = int( Out.size() ); }
            else { auto& P = Out[Out.size() - std::size_t( Left )]; P.m_Line = Line; P.m_Text = std::string( T ); --Left; }
        }
        return Out;
    }

    // The parts and copies a list of mistakes names: every name written as part 'name' (a copy is 'leg.2', its part 'leg')
    inline std::set<std::string> NamedParts( const std::vector<std::string>& Errors )
    {
        std::set<std::string> Out;
        for( auto& E : Errors )
            for( std::size_t i = E.find( "part '" ); i != std::string::npos; i = E.find( "part '", i + 1 ) )
                if( const auto e = E.find( '\'', i + 6 ); e != std::string::npos ) Out.insert( E.substr( i + 6, e - i - 6 ) );
        return Out;
    }

    // The parameters a part's size, place, turn, arguments, copies and groups are worked out from, through the Value formulas too
    inline std::set<std::string> ParamsOf( const source& S, std::size_t iPart )
    {
        std::set<std::string> Names, Seen, Out;
        auto Take = [&]( const std::string& Formula )
        {
            for( std::size_t i = 0; i < Formula.size(); )
            {
                const auto c = static_cast<unsigned char>( Formula[i] );
                if( !( std::isalpha( c ) || c == '_' ) ) { ++i; continue; }
                std::size_t j = i; while( j < Formula.size() && ( std::isalnum( static_cast<unsigned char>( Formula[j] ) ) || Formula[j] == '_' ) ) ++j;
                Names.insert( Formula.substr( i, j - i ) ); i = j;
            }
        };
        if( iPart >= S.m_Parts.size() ) return Out;
        const auto& P = S.m_Parts[iPart];
        for( auto* p3 : { &P.m_Size, &P.m_Pos, &P.m_Rot } ) for( auto& F : *p3 ) Take( F );
        for( auto& A : S.m_Args )    if( A.m_Part == P.m_Name && A.m_Name != "cuts" ) Take( A.m_Value );
        for( auto& A : S.m_Args )    if( A.m_Name == "cuts" && A.m_Part != P.m_Name )     // a part that is cut is reached by what moves and sizes its cutter
        {
            bool In = false; for( auto& W : details::Words( A.m_Value ) ) In |= W == P.m_Name;
            if( In ) for( auto& C : S.m_Parts ) if( C.m_Name == A.m_Part ) for( auto* p3 : { &C.m_Size, &C.m_Pos, &C.m_Rot } ) for( auto& F : *p3 ) Take( F );
        }
        for( auto& R : S.m_Repeats ) if( R.m_Part == P.m_Name ) { Take( R.m_Count ); for( auto& F : R.m_Step ) Take( F ); Take( R.m_Turn ); }
        for( int u = P.m_iUse; u >= 0 && u < int( S.m_Used.size() ); u = S.m_Used[std::size_t( u )].m_iOuter ) { for( auto& F : S.m_Used[std::size_t( u )].m_Pos ) Take( F ); Take( S.m_Used[std::size_t( u )].m_Turn ); }
        for( auto& H : S.m_Hinges )
        {
            bool In = false; for( auto& W : details::Words( H.m_Parts ) ) In |= W == P.m_Name;
            if( In ) { for( auto& F : H.m_At ) Take( F ); Take( H.m_Angle ); }
        }
        for( auto& G : S.m_Groups )
        {
            bool In = false; for( auto& W : details::Words( G.m_Parts ) ) In |= W == P.m_Name;
            if( In ) { Take( G.m_Count ); for( auto& F : G.m_Pos ) Take( F ); for( auto& F : G.m_Step ) Take( F ); Take( G.m_Turn ); }
        }
        // A name that is a Value brings the names of its own formula
        for( bool More = true; More; )
        {
            More = false;
            for( auto& V : S.m_Values ) if( Names.count( V.m_Name ) && Seen.insert( V.m_Name ).second ) { Take( V.m_Formula ); More = true; }
        }
        for( auto& Pa : S.m_Params ) if( Names.count( Pa.m_Name ) ) Out.insert( Pa.m_Name );
        return Out;
    }

    //----------------------------------------------------------------------------------------------
    // A HANDLE: one size of a part, dragged in the picture. It does what a slider does and nothing more: it changes the one
    // input the size comes from, and the formula stays as it is written. A size that comes from several inputs, or from none,
    // cannot be dragged, and the handle says what drives it. Nothing is saved for a handle: it is worked out from the file as
    // it stands, so there is no new kind of thing in the file.
    //----------------------------------------------------------------------------------------------
    struct handle
    {
        bool                        m_bDrag = false;        // a drag changes m_Param
        std::string                 m_Param;                // the one input the size comes from
        std::vector<std::string>    m_Drivers;              // every input the size comes from, in the file's order
        std::string                 m_Formula;              // the size as it is written
        float                       m_Size = 0;             // what it comes to now
        float                       m_Low = 0, m_High = 0;  // the smallest and the largest size a drag can reach
        std::string                 m_Words;                // what the handle says
    };

    namespace details
    {
        /// What a formula comes to with the sliders as they stand. k is 0: of a group, the first copy is the one that is asked.
        // NoStep: one input taken as it is given, between its steps (for the search of a drag).
        inline bool FormulaAt( const source& S, const std::string& Text, const std::map<std::string, float>& Sliders, float& Out, const std::string& NoStep = {} )
        {
            std::map<std::string, float> Values; std::string Why;
            for( auto& P : S.m_Params ) { const auto It = Sliders.find( P.m_Name ); Values[P.m_Name] = It == Sliders.end() ? P.m_Value : P.m_Name == NoStep ? It->second : Snap( P, It->second ); }
            for( auto& V : S.m_Values ) { float v = 0; if( !Formula( V.m_Formula, Values, v, Why ) ) return false; Values[V.m_Name] = v; }
            Values.emplace( "k", 0.0f );
            return Formula( Text, Values, Out, Why );
        }
    }

    inline handle SizeHandle( const source& S, std::size_t iPart, int Axis, const std::map<std::string, float>& Sliders = {} )
    {
        handle H;
        if( iPart >= S.m_Parts.size() || Axis < 0 || Axis > 2 ) { H.m_Words = "there is no such size"; return H; }
        const auto& P = S.m_Parts[iPart];
        H.m_Formula = P.m_Size[std::size_t( Axis )];
        if( !details::FormulaAt( S, H.m_Formula, Sliders, H.m_Size ) ) { H.m_Words = std::format( "the size \"{}\" cannot be worked out as the file stands", H.m_Formula ); return H; }

        // The inputs it comes from: the names in the formula, and in the formulas of the values it names
        std::set<std::string> Names, Seen;
        auto Take = [&]( const std::string& F )
        {
            for( std::size_t i = 0; i < F.size(); )
            {
                const auto c = static_cast<unsigned char>( F[i] );
                if( !( std::isalpha( c ) || c == '_' ) ) { ++i; continue; }
                std::size_t j = i; while( j < F.size() && ( std::isalnum( static_cast<unsigned char>( F[j] ) ) || F[j] == '_' ) ) ++j;
                Names.insert( F.substr( i, j - i ) ); i = j;
            }
        };
        Take( H.m_Formula );
        for( bool More = true; More; )
        {
            More = false;
            for( auto& V : S.m_Values ) if( Names.count( V.m_Name ) && Seen.insert( V.m_Name ).second ) { Take( V.m_Formula ); More = true; }
        }
        for( auto& Pa : S.m_Params ) if( Names.count( Pa.m_Name ) ) H.m_Drivers.push_back( Pa.m_Name );

        const char* const axis[] = { "X", "Y", "Z" };
        if( H.m_Drivers.empty() )
        {
            H.m_Words = std::format( "the {} size of '{}' is written as \"{}\": it comes from no input, so there is nothing to drag. Write an input's name there to make it one", axis[Axis], P.m_Name, H.m_Formula );
            return H;
        }
        if( H.m_Drivers.size() > 1 )
        {
            std::string L; for( std::size_t i = 0; i < H.m_Drivers.size(); ++i ) L += ( i == 0 ? "" : i + 1 == H.m_Drivers.size() ? " and " : ", " ) + H.m_Drivers[i];
            H.m_Words = std::format( "the {} size of '{}' is \"{}\", which comes from {}: a handle changes one input, so move their sliders", axis[Axis], P.m_Name, H.m_Formula, L );
            return H;
        }
        H.m_Param = H.m_Drivers[0];
        const param* pP = nullptr; for( auto& Pa : S.m_Params ) if( Pa.m_Name == H.m_Param ) pP = &Pa;
        auto L = Sliders; float A = 0, B = 0;
        L[H.m_Param] = pP->m_Min; const bool GoodA = details::FormulaAt( S, H.m_Formula, L, A );
        L[H.m_Param] = pP->m_Max; const bool GoodB = details::FormulaAt( S, H.m_Formula, L, B );
        if( !GoodA || !GoodB || A == B )
        {
            H.m_Words = std::format( "the {} size of '{}' is \"{}\", and '{}' does not change it between {} and {}", axis[Axis], P.m_Name, H.m_Formula, H.m_Param, pP->m_Min, pP->m_Max );
            return H;
        }
        H.m_bDrag = true; H.m_Low = std::min( A, B ); H.m_High = std::max( A, B );
        H.m_Words = H.m_Formula == H.m_Param
            ? std::format( "drag: this is '{}' ({} to {})", H.m_Param, pP->m_Min, pP->m_Max )
            : std::format( "drag: this is \"{}\", so the drag changes '{}' ({} to {}) and the formula stays", H.m_Formula, H.m_Param, pP->m_Min, pP->m_Max );
        return H;
    }

    // A drag of that size to Wanted metres. -> true: the slider of the handle's input is changed, to the value that brings the size
    // as near to Wanted as the input's range and step allow. -> false: nothing is changed, and Words says why.
    inline bool DragSize( const source& S, std::size_t iPart, int Axis, float Wanted, std::map<std::string, float>& Sliders, std::string& Words )
    {
        const handle H = SizeHandle( S, iPart, Axis, Sliders );
        if( !H.m_bDrag ) { Words = H.m_Words; return false; }
        const param* pP = nullptr; for( auto& Pa : S.m_Params ) if( Pa.m_Name == H.m_Param ) pP = &Pa;
        auto At = [&]( float v ) { auto L = Sliders; L[H.m_Param] = v; float Out = 0; details::FormulaAt( S, H.m_Formula, L, Out ); return Out; };
        float Lo = pP->m_Min, Hi = pP->m_Max;
        const float AtLo = At( Lo ), AtHi = At( Hi ); const bool Rising = AtHi > AtLo;
        float v = 0;
        if(      Rising ? Wanted <= AtLo : Wanted >= AtLo ) v = Lo;
        else if( Rising ? Wanted >= AtHi : Wanted <= AtHi ) v = Hi;
        else
        {
            // looked for without the input's steps, and put on a step afterwards: the nearest step, not the one the search ends at
            auto Smooth = [&]( float x ) { auto L = Sliders; L[H.m_Param] = x; float Out = 0; details::FormulaAt( S, H.m_Formula, L, Out, H.m_Param ); return Out; };
            for( int i = 0; i < 40; ++i ) { const float Mid = 0.5f * ( Lo + Hi ); if( ( Smooth( Mid ) < Wanted ) == Rising ) Lo = Mid; else Hi = Mid; }
            v = 0.5f * ( Lo + Hi );
        }
        v = pP->m_Step > 0 ? Snap( *pP, v ) : std::round( v * 10000.0f ) / 10000.0f;       // a tenth of a millimetre: no tail of digits on the slider
        v = std::min( pP->m_Max, std::max( pP->m_Min, v ) );
        Sliders[H.m_Param] = v;
        Words = std::format( "'{}' is now {:g}: the size is {:.3f} m", H.m_Param, v, At( v ) );
        return true;
    }
}

//--------------------------------------------------------------------------------------------------
// Collision: the few plain shapes a game needs in place of the parts. Knows nothing of any physics engine.
//--------------------------------------------------------------------------------------------------
namespace xparts
{
    struct collider
    {
        enum kind : std::int32_t { box_v, cylinder_v, sphere_v, capsule_v };
        kind                m_Kind   = box_v;
        vec3                m_C      = {};                                                      // its middle
        std::array<vec3, 3> m_Axis   = { vec3{ 1, 0, 0 }, vec3{ 0, 1, 0 }, vec3{ 0, 0, 1 } };   // its own X, Y, Z in the model; a cylinder and a capsule lie along their Y
        vec3                m_Size   = {};                                                      // box: its three sides. cylinder, capsule: width, whole length, width. sphere: its width three times
        std::int32_t        m_iHinge = -1;                                                      // the hinge it turns with, or -1: it stands still
        std::int32_t        m_nParts = 1;                                                       // how many solids it stands for
        std::string         m_Name;                                                             // the largest of them
        float               m_Volume = 0;                                                       // m3 of the solids it stands for (parts that overlap count twice)
    };
    struct collider_options
    {
        std::int32_t m_Budget = 0;          // the most shapes for what stands still; 0: by the model's size (longest side under 1 m: 1, under 2 m: 4, else 8). A Value named "colliders" in the file says it too
        float        m_Skin   = 0.02f;      // a part that makes a larger round one grow by no more than this is swallowed by it, and the round one keeps its shape
        float        m_Gap    = 0.25f;      // parts join into one box when that makes the larger grow by no more than this along any side: gaps a body cannot enter are closed
        float        m_Thin   = 0.05f;      // a stick thinner than this gives no shape (a ray under a foot hits it one picture and misses it the next), unless the file says collide 1
    };

    // -> the shapes, what stands still first. Each hinge gets one box for all that hangs on it.
    // pLeftOut: the parts one could bump into that get no shape and lie in none (sticks thinner than m_Thin), each name once
    inline std::vector<collider> Colliders( const source& S, const model& M, collider_options O = {}, std::vector<std::string>* pLeftOut = nullptr )
    {
        using namespace details;
        std::vector<collider> L;
        std::vector<const solid*> Sticks;
        if( pLeftOut ) pLeftOut->clear();
        if( !M.m_Errors.empty() ) return L;
        if( O.m_Budget <= 0 )
        {
            const float Longest = std::max( { M.m_Box.m_Max[0] - M.m_Box.m_Min[0], M.m_Box.m_Max[1] - M.m_Box.m_Min[1], M.m_Box.m_Max[2] - M.m_Box.m_Min[2] } );
            O.m_Budget = Longest < 1 ? 1 : Longest < 2 ? 4 : 8;
            for( auto& V : S.m_Values ) if( V.m_Name == "colliders" ) { float v = 0; std::string Why; if( Formula( V.m_Formula, {}, v, Why ) && v >= 1 ) O.m_Budget = int( v ); }
        }
        // A small prop is one shape round all of it, its thin legs too (a stool is not only its seat). Elsewhere a stick gives no shape.
        const bool KeepSticks = O.m_Budget == 1;
        for( auto& So : M.m_Solids )
        {
            if( So.m_Collide == 0 ) continue;
            for( std::size_t b = 0; b < So.m_Boxes.size(); ++b )
            {
                const auto& B = So.m_Boxes[b];
                collider C; C.m_C = B.m_C; C.m_Axis = B.m_Axis; C.m_Size = Mul( B.m_Half, 2 ); C.m_iHinge = So.m_iHinge; C.m_Name = So.m_Name; C.m_Volume = So.m_Volume / float( So.m_Boxes.size() ); C.m_nParts = b == 0 ? 1 : 0;      // a solid of several boxes (a tube's stretches) is one part
                if( So.m_Round == 3 ) { C.m_Kind = collider::capsule_v; C.m_Axis = { B.m_Axis[1], B.m_Axis[0], B.m_Axis[2] }; C.m_Size = { C.m_Size[1], C.m_Size[0], C.m_Size[2] }; }     // a stretch lies along its first side
                else if( So.m_Round == 1 ) C.m_Kind = collider::cylinder_v;
                else if( So.m_Round == 2 ) C.m_Kind = collider::sphere_v;
                std::array<float, 3> Sorted = C.m_Size; std::sort( Sorted.begin(), Sorted.end() );
                if( So.m_Collide != 1 && !KeepSticks && Sorted[1] < O.m_Thin ) { if( So.m_Collide < 0 && ( Sticks.empty() || Sticks.back() != &So ) ) Sticks.push_back( &So ); continue; }      // a stick
                L.push_back( std::move( C ) );
            }
        }

        // The box in A's own directions that holds both A and B, and how much A grows by it along its worst side
        auto Joined = [&]( const collider& A, const collider& B, float& Grow )
        {
            collider J = A; J.m_Kind = collider::box_v;
            vec3 Lo = Mul( A.m_Size, -0.5f ), Hi = Mul( A.m_Size, 0.5f );
            for( int k = 0; k < 8; ++k )
            {
                vec3 P = B.m_C; for( int a = 0; a < 3; ++a ) P = Add( P, Mul( B.m_Axis[a], ( ( k >> a ) & 1 ? 0.5f : -0.5f ) * B.m_Size[a] ) );
                const vec3 d = Sub( P, A.m_C );
                for( int a = 0; a < 3; ++a ) { const float v = Dot( d, A.m_Axis[a] ); Lo[a] = std::min( Lo[a], v ); Hi[a] = std::max( Hi[a], v ); }
            }
            Grow = 0;
            for( int a = 0; a < 3; ++a ) { Grow = std::max( Grow, ( Hi[a] - Lo[a] ) - A.m_Size[a] ); J.m_C = Add( J.m_C, Mul( A.m_Axis[a], 0.5f * ( Hi[a] + Lo[a] ) ) ); J.m_Size[a] = Hi[a] - Lo[a]; }
            J.m_nParts = A.m_nParts + B.m_nParts; J.m_Volume = A.m_Volume + B.m_Volume;
            return J;
        };
        auto Room = []( const collider& C ) { return C.m_Size[0] * C.m_Size[1] * C.m_Size[2]; };
        auto Count = [&]( int iHinge ) { int n = 0; for( auto& C : L ) n += C.m_iHinge == iHinge; return n; };
        // Join, the smallest growth first: first whatever is allowed (Skin: swallowed, Gap: one box), then down to the budget whatever it costs
        for( ;; )
        {
            int bi = -1, bj = -1; float Best = 1e30f; bool Forced = false;
            for( int Pass = 0; Pass < 2 && bi < 0; ++Pass )
                for( int i = 0; i < int( L.size() ); ++i ) for( int j = 0; j < int( L.size() ); ++j )
                {
                    if( i == j || L[i].m_iHinge != L[j].m_iHinge || Room( L[i] ) < Room( L[j] ) || ( Room( L[i] ) == Room( L[j] ) && i > j ) ) continue;      // i is the larger
                    const int Most = L[i].m_iHinge < 0 ? O.m_Budget : 1;
                    float Grow = 0; (void)Joined( L[i], L[j], Grow );
                    if( Pass == 0 ? Grow > O.m_Gap : Count( L[i].m_iHinge ) <= Most ) continue;
                    if( Grow < Best ) { Best = Grow; bi = i; bj = j; Forced = Pass == 1; }
                }
            if( bi < 0 ) break;
            float Grow = 0; collider J = Joined( L[bi], L[bj], Grow );
            if( !Forced && Grow <= O.m_Skin && L[bi].m_Kind != collider::box_v ) { J = L[bi]; J.m_nParts += L[bj].m_nParts; J.m_Volume += L[bj].m_Volume; }       // swallowed: a round shape keeps its shape and size (a box just grows)
            L[bi] = std::move( J ); L.erase( L.begin() + bj );
        }
        // A stick that ended up outside every shape is something one walks through: say which parts
        if( pLeftOut ) for( auto p : Sticks )
        {
            bool Covered = true;
            for( auto& B : p->m_Boxes )
            {
                bool In = false;
                for( auto& C : L ) { obox Bx{ C.m_C, C.m_Axis, Mul( C.m_Size, 0.5f ) }; if( Bx.Holds( B.m_C, 0.01f ) ) { In = true; break; } }
                Covered = Covered && In;
            }
            const std::string& Name = S.m_Parts[p->m_iPart].m_Name;
            if( !Covered && std::find( pLeftOut->begin(), pLeftOut->end(), Name ) == pLeftOut->end() ) pLeftOut->push_back( Name );
        }
        std::stable_sort( L.begin(), L.end(), []( const collider& A, const collider& B ) { return ( A.m_iHinge < 0 ) > ( B.m_iHinge < 0 ) || ( ( A.m_iHinge < 0 ) == ( B.m_iHinge < 0 ) && A.m_iHinge < B.m_iHinge ); } );
        return L;
    }
}

#ifdef XRAW3D_H
namespace xparts
{
    // The finished model as an xraw3d geom: one mesh a solid, triangles, one normal and one UV a corner.
    // UVs: each corner is laid flat along the axis its normal points along most, one texture repeat a metre,
    // so a texture has the same scale on every model.
    inline void Build( const source& S, const model& M, xraw3d::geom& G )
    {
        using geom = xraw3d::geom;
        G.Kill();

        G.m_MaterialInstance.resize( S.m_Materials.size() );
        for( std::size_t i = 0; i < S.m_Materials.size(); ++i ) G.m_MaterialInstance[i].m_Name = S.m_Materials[i].m_Name;     // the file's own short name, whatever Path says: the model's slot is found by it, and Path only says which material goes on that slot
        for( auto& F : S.m_Finishes ) for( std::size_t i = 0; i < S.m_Materials.size(); ++i ) if( S.m_Materials[i].m_Name == F.m_Material )
        {
            // the same names and forms the model importer gives a material's constants, so the material import makes the instance from them
            using mi = geom::material_instance;
            auto& P = G.m_MaterialInstance[i].m_Params;
            P.push_back( { mi::params_type::F4, "DiffuseColor",    std::format( "{},{},{},1", F.m_R, F.m_G, F.m_B ) } );
            P.push_back( { mi::params_type::F1, "RoughnessFactor", std::format( "{}", F.m_Rough ) } );
            P.push_back( { mi::params_type::F1, "MetallicFactor",  std::format( "{}", F.m_Metal ) } );
            // (version 4) the two constants the material import already knows from other models: a colour above 0 makes the material lit by
            // itself, an opacity below 1 makes it blend (the import then takes the project's translucent material)
            if( F.m_Glow > 0 )        P.push_back( { mi::params_type::F4, "EmissiveColor", std::format( "{},{},{},1", F.m_R * F.m_Glow, F.m_G * F.m_Glow, F.m_B * F.m_Glow ) } );
            if( F.m_Opacity < 1.0f )  P.push_back( { mi::params_type::F1, "OpacityFactor", std::format( "{}", F.m_Opacity ) } );
        }

        G.m_Mesh.resize( M.m_Solids.size() );
        for( std::size_t iSolid = 0; iSolid < M.m_Solids.size(); ++iSolid )
        {
            const auto& So = M.m_Solids[iSolid];
            G.m_Mesh[iSolid].m_Name      = So.m_Name;
            G.m_Mesh[iSolid].m_ScenePath = S.m_Name + "/" + So.m_Name;
            G.m_Mesh[iSolid].m_nBones    = 0;

            // Texture coordinates are the position in metres, seen flat from the side the TRIANGLE faces (X, Y or Z): a texture keeps
            // its size whatever the part's size. The side is the triangle's, not the corner's: on a round part two corners of one
            // triangle can face different sides, and a triangle mapped from two sides at once smears the texture. So a corner that
            // triangles of two sides share becomes two vertices.
            // On a round side the texture goes round it instead (side 3): no smear and one seam, where the turn began.
            // All of it divided by the material's Size, the metres one repeat covers.
            std::vector<std::array<std::int32_t, 8>> Made( So.m_Corners.size(), std::array<std::int32_t, 8>{ -1, -1, -1, -1, -1, -1, -1, -1 } );      // by side, and by side with the texture turned
            // THE GRAIN. A texture with a grain (wood) has it along its width. On a part it must run along the part: along a spoke,
            // a handle, a post, a brace, not round or across it. Which way is asked by the material (Grain 1) or by the part's
            // Arg grain (0 as the texture lies, 1 along, 2 across).
            // A flat side of such a part is textured in the PART's own directions, not the model's (so a board that lies askew
            // carries its grain along itself, and the texture stays on the part wherever it stands): of the part's two directions
            // in that face, the longer is the texture's width. A round side has the texture turned when the part is longer along
            // it than it is thick; a disc or a rim keeps the grain round it.
            // A vertex is made by the mapping it has: 0 to 2 the model's sides, 3 round, 4 to 6 the part's own sides, 7 round and turned.
            bool RoundLonger = false;
            {
                float U0 = 0, U1 = 0, V0 = 0, V1 = 0; bool bAny = false;
                for( auto& Co : So.m_Corners )
                {
                    if( !Co.m_isWrapped ) continue;
                    if( !bAny ) { U0 = U1 = Co.m_U; V0 = V1 = Co.m_V; bAny = true; }
                    U0 = std::min( U0, Co.m_U ); U1 = std::max( U1, Co.m_U ); V0 = std::min( V0, Co.m_V ); V1 = std::max( V1, Co.m_V );
                }
                RoundLonger = ( V1 - V0 ) >= ( U1 - U0 ) / pi_v;       // (round it is pi times its thickness)
            }
            const obox* pOwn = So.m_Boxes.size() == 1 ? &So.m_Boxes[0] : nullptr;       // (a tube has a box a stretch: its flat ends stay as they were)
            int OwnGrain = 1;                                                           // set by the triangle that asks: 1 along, 2 across
            auto Vertex = [&]( int iCorner, int SideAndTurn, float PerMetre ) -> std::int32_t
            {
                const int Side = SideAndTurn & 3; const bool Turned = SideAndTurn >= 4 && SideAndTurn < 7;      // (4 to 6: Side is the part's own side)
                auto& Slot = Made[std::size_t( iCorner )][std::size_t( SideAndTurn )];
                if( Slot >= 0 ) return Slot;
                const auto& Co = So.m_Corners[std::size_t( iCorner )];
                geom::vertex Vx;
                std::memset( static_cast<void*>(&Vx), 0, sizeof(Vx) );
                Vx.m_Position        = xmath::fvec3( Co.m_Pos[0], Co.m_Pos[1], Co.m_Pos[2] );
                Vx.m_nNormals        = 1;
                Vx.m_BTN[0].m_Normal = xmath::fvec3( Co.m_Normal[0], Co.m_Normal[1], Co.m_Normal[2] );
                Vx.m_nUVs            = 1;
                Vx.m_UV[0]           = Side == 3 ? xmath::fvec2( Co.m_U, Co.m_V ) : Side == 1 ? xmath::fvec2( Co.m_Pos[0], Co.m_Pos[2] ) : Side == 0 ? xmath::fvec2( Co.m_Pos[2], Co.m_Pos[1] ) : xmath::fvec2( Co.m_Pos[0], Co.m_Pos[1] );
                if( SideAndTurn == 7 ) Vx.m_UV[0] = xmath::fvec2( Co.m_V, Co.m_U );
                else if( Turned )
                {
                    const int  s = Side, a = ( s + 1 ) % 3, b = ( s + 2 ) % 3;             // the part's directions in this face
                    const bool aLong = pOwn->m_Half[a] >= pOwn->m_Half[b];
                    const int  w = ( aLong == ( OwnGrain == 1 ) ) ? a : b, h = w == a ? b : a;
                    const vec3 D = details::Sub( Co.m_Pos, pOwn->m_C );
                    Vx.m_UV[0] = xmath::fvec2( details::Dot( D, pOwn->m_Axis[std::size_t( w )] ), details::Dot( D, pOwn->m_Axis[std::size_t( h )] ) );
                }
                Vx.m_UV[0]           = xmath::fvec2( Vx.m_UV[0].m_X * PerMetre, Vx.m_UV[0].m_Y * PerMetre );
                Slot = std::int32_t( G.m_Vertex.size() );
                G.m_Vertex.push_back( Vx );
                return Slot;
            };
            for( std::size_t iTri = 0; iTri < So.m_Triangles.size(); ++iTri )
            {
                const auto& T = So.m_Triangles[iTri];
                // (after a cut a solid wears two materials; a corner belongs to triangles of one of them only, so its vertex is made once)
                const std::int32_t iMaterial = So.m_TriMaterial.empty() ? So.m_iMaterial : So.m_TriMaterial[iTri];
                const float PerMetre = 1.0f / S.m_Materials[std::size_t( iMaterial )].m_Size;
                geom::facet F;
                std::memset( static_cast<void*>(&F), 0, sizeof(F) );
                F.m_iMesh = int(iSolid); F.m_nVertices = 3; F.m_iMaterialInstance = iMaterial;
                const auto& A = So.m_Corners[T[0]].m_Pos;
                const auto  N = details::Norm( details::Cross( details::Sub( So.m_Corners[T[1]].m_Pos, A ), details::Sub( So.m_Corners[T[2]].m_Pos, A ) ) );
                const float ax = std::abs( N[0] ), ay = std::abs( N[1] ), az = std::abs( N[2] );
                const bool  Round = So.m_Corners[T[0]].m_isWrapped && So.m_Corners[T[1]].m_isWrapped && So.m_Corners[T[2]].m_isWrapped;
                const int   Side = Round ? 3 : ( ay >= ax && ay >= az ) ? 1 : ( ax >= az ? 0 : 2 );
                const int   Grain = So.m_Grain >= 0 ? So.m_Grain : S.m_Materials[std::size_t( iMaterial )].m_Grain;
                int Mapping = Side;
                if( Grain > 0 && Round ) Mapping = ( ( Grain == 1 ) == RoundLonger ) ? 7 : 3;
                else if( Grain > 0 && pOwn )
                {
                    // the part's own side this triangle faces
                    const float d0 = std::abs( details::Dot( N, pOwn->m_Axis[0] ) ), d1 = std::abs( details::Dot( N, pOwn->m_Axis[1] ) ), d2 = std::abs( details::Dot( N, pOwn->m_Axis[2] ) );
                    Mapping = 4 + ( ( d0 >= d1 && d0 >= d2 ) ? 0 : ( d1 >= d2 ? 1 : 2 ) );
                    OwnGrain = Grain;
                }
                for( int k = 0; k < 3; ++k ) F.m_iVertex[k] = Vertex( int( T[k] ), Mapping, PerMetre );
                F.m_Plane.m_Normal = xmath::fvec3( N[0], N[1], N[2] );
                F.m_Plane.m_D      = -details::Dot( N, A );
                G.m_Facet.push_back( F );
            }
        }
    }
}
#endif
#endif
